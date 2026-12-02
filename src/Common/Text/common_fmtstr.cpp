// FmtStr, the formatted string made of a string id and its values, FmtStr::Val, and the mission
// log pack helpers.
//
// A FmtStr holds a string resource id plus typed values (numbers, strings, nav markers) that fill
// the placeholders of the resource text; AppendMissionLogData, ExtractMissionLogData and
// PackMissionLogData serialise one into the mission log buffer. Declared in common_text.h.
//
// Retail: Common.dll.

#include "common_text.h"
#include "dacom.h"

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
    header->type = type;
    if (type == 0)
    {
        header->count = 0;
        return 8;
    }
    if (type == 1)
    {
        header->count = 1;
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
    m_Next = nullptr;
    value = (unsigned int)(std::uintptr_t)inData;
    m_TypeTag = inType;
    m_Flags = inFlags;
}

FmtStr::Val::Val(void const* src, int& outConsumed)
{
    // FUN_0630d660: from a serialized Val, reporting the bytes consumed.
    m_Next = nullptr;
    outConsumed = InitFromVoid(src);
}

FmtStr::Val::Val(void const* src)
{
    // FUN_0630d680
    m_Next = nullptr;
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
    if (m_TypeTag == FmtStr::TAG_FMT_STR)
    {
        if (subtree != nullptr)
        {
            Val* child = subtree->m_Head;
            while (child != nullptr)
            {
                Val* nextChild = child->m_Next;
                delete child;
                child = nextChild;
            }
            subtree->m_Head = nullptr;
            // Retail calls operator delete directly; ~FmtStr on the emptied subtree does nothing.
            delete subtree;
        }
    }
    else if (m_TypeTag == FmtStr::TAG_NAV_MARKER)
    {
        // No null test, no store afterwards.
        delete marker;
    }
}

FmtStr::Val const& FmtStr::Val::operator=(const Val& other)
{
    // FUN_0630d6c0. Next, TypeTag and Flags are copied shallowly; 0x21/0x4E payloads get a
    // fresh deep copy, as CopyFmtStrChain does. No self-assignment guard, as retail.
    m_Next = other.m_Next;
    value = other.value; // the raw payload dword, whatever the tag
    m_TypeTag = other.m_TypeTag;
    m_Flags = other.m_Flags;

    if (m_TypeTag == FmtStr::TAG_FMT_STR)
    {
        // VC6 operator new returns null on failure (hence nothrow); a null subtree skips the
        // copy.
        FmtStr* const newSub = new (std::nothrow) FmtStr();
        if (newSub != nullptr)
            *newSub = *other.subtree;
        subtree = newSub;
    }
    else if (m_TypeTag == FmtStr::TAG_NAV_MARKER)
    {
        // The new block is not null-tested, as retail.
        NavMarker* const newBlock = new (std::nothrow) NavMarker;
        *newBlock = *other.marker;
        marker = newBlock;
    }
    return *this;
}

bool FmtStr::Val::operator==(const Val& other) const
{
    // FUN_0630d770
    if (m_TypeTag != other.m_TypeTag)
    {
        return false;
    }
    if (m_TypeTag == FmtStr::TAG_NAV_MARKER)
    {
        // Dwords 0..1 compare as integers, dwords 2..4 (presumably the position) with a float
        // epsilon. Neither payload is null-tested.
        unsigned int const* thisData = marker->data;
        unsigned int const* otherData = other.marker->data;
        if (thisData[0] != otherData[0] || thisData[1] != otherData[1])
        {
            return false;
        }
        for (int i = 2; i < 5; i++)
        {
            // x87: the square stays unrounded against 0.01f; NaN is unequal. The dwords hold
            // float bit patterns.
            float fa = *reinterpret_cast<float const*>(&thisData[i]);
            float fb = *reinterpret_cast<float const*>(&otherData[i]);
            double const delta = (double)fa - (double)fb;
            double const diff = delta * delta;
            if (!(diff <= 0.01f))
            {
                return false;
            }
        }
        return true;
    }
    if (m_TypeTag != FmtStr::TAG_FMT_STR)
        return value == other.value;

    // MadLibId first, then both child lists. Neither subtree is null-tested.
    FmtStr const* thisSub = subtree;
    FmtStr const* otherSub = other.subtree;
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
        a = a->m_Next;
        b = b->m_Next;
    }
    return a == nullptr && b == nullptr;
    // Default: compare the values themselves
}

void* FmtStr::Val::operator new(size_t size)
{
    // FUN_062fd560
    return malloc(size);
}

void FmtStr::Val::operator delete(void* ptr)
{
    // FUN_062fd570
    free(ptr);
}

int FmtStr::Val::InitFromVoid(const void* src)
{
    // FUN_0630d5a0: deserialize a Val from raw bytes.
    const FmtValFlat* rec = static_cast<const FmtValFlat*>(src);
    unsigned short tag = rec->typeTag;
    m_TypeTag = tag;
    m_Flags = rec->flags;

    if (tag == FmtStr::TAG_FMT_STR)
    {
        // A nested subtree: the bytes unflatten consumed plus this node's 3-byte header.
        // A failed allocation is not tested: retail unflattens into the null subtree and faults;
        // so does the port.
        FmtStr* sub = new (std::nothrow) FmtStr();
        subtree = sub;
        int const consumed = sub->Unflatten((void*)&rec->subtree, 0);
        return consumed + 3;
    }
    if (tag == FmtStr::TAG_NAV_MARKER)
    {
        // Data block: 5 dwords, filled with no null test.
        NavMarker* block = new (std::nothrow) NavMarker;
        const unsigned int* srcBlock = rec->marker.data;
        for (int i = 0; i < 5; i++)
        {
            block->data[i] = srcBlock[i];
        }
        marker = block;
        return 0x17;
    }
    // Simple value: 4 bytes
    value = rec->value;
    return 7;
}

unsigned int FmtStr::Val::Flatten(void* dest, unsigned int maxSize) const
{
    // FUN_0630d460: serialize this node.
    unsigned char* p = static_cast<unsigned char*>(dest);
    FmtValFlat* const rec = static_cast<FmtValFlat*>(dest);
    rec->typeTag = m_TypeTag;
    rec->flags = m_Flags;

    if (m_TypeTag == FmtStr::TAG_FMT_STR)
    {
        // A 9-byte header (tag, flags, the subtree's MadLibId, child count), then the children;
        // the result is the bytes written. The subtree is not null-tested.
        FmtStr const* sub = subtree;
        rec->subtree.madLibID = sub->m_MadLibID;
        unsigned int nodeCount = 0;
        for (Val* v = sub->m_Head; v != nullptr; v = v->m_Next)
        {
            nodeCount++;
        }
        unsigned short childCount = (unsigned short)nodeCount;
        rec->subtree.nodeCount = childCount;
        // Recursively flatten each child starting at P+9
        unsigned char* cur = p + 9;
        unsigned int remaining = maxSize - 6;
        for (Val* v = sub->m_Head; v != nullptr; v = v->m_Next)
        {
            unsigned int written = v->Flatten(cur, remaining);
            cur += written;
            remaining -= written;
        }
        return (unsigned int)(cur - p);
    }
    if (m_TypeTag == FmtStr::TAG_NAV_MARKER)
    {
        // Copy 5 dwords from Data block
        unsigned int const* srcBlock = marker->data;
        unsigned int* destBlock = rec->marker.data;
        for (int i = 0; i < 5; i++)
        {
            destBlock[i] = srcBlock[i];
        }
        return 0x17;
    }
    // Simple value: 4 bytes
    rec->value = value;
    return 7;
}

unsigned int FmtStr::Val::GetFlattenedSize() const
{
    // FUN_06263a20
    if (m_TypeTag != FmtStr::TAG_FMT_STR)
    {
        if (m_TypeTag == FmtStr::TAG_NAV_MARKER)
        {
            return 0x17;
        }
        return 7;
    }
    // A nested subtree, not null-tested.
    unsigned int total = 6;
    for (Val* v = subtree->m_Head; v != nullptr; v = v->m_Next)
    {
        total += v->GetFlattenedSize();
    }
    return total + 3;
}

namespace
{
    // The tail link every append_* inlines: walk to the last node and store the new one there,
    // or into Head when the list is empty.
    void LinkFmtStrTail(FmtStr& str, FmtStr::Val* node)
    {
        FmtStr::Val** link = &str.m_Head;
        while (*link != nullptr)
            link = &(*link)->m_Next;
        *link = node;
    }

    // The simple append_* bodies (FUN_0630d980 system ... FUN_0630dd50 loot): a malloc'd node;
    // when that fails nothing happens (the counter does not move either). Otherwise Flags = the
    // kind's counter (post-incremented), and the node goes to the tail.
    void AppendValueNode(FmtStr& str, unsigned short tag, unsigned int value, unsigned char& counter)
    {
        FmtStr::Val* const node = static_cast<FmtStr::Val*>(malloc(sizeof(FmtStr::Val)));
        if (node == nullptr)
            return;
        node->m_Flags = counter;
        ++counter;
        node->value = value;
        node->m_Next = nullptr;
        node->m_TypeTag = tag;
        LinkFmtStrTail(str, node);
    }

    // FUN_0630de20 (operator= and the (id, list) ctor): free Dest's chain, then copy Src node by
    // node. Tag 0x4E gets a fresh block filled without a null test, tag 0x21 a new FmtStr (null
    // on failure, else operator=); the source payload is not null-tested either. Retail quirk
    // kept: a failed node malloc stores 0 into the current link, and the next node's link is
    // then taken from that null node.
    void CopyFmtStrChain(FmtStr& dest, FmtStr::Val const* src)
    {
        dest.Destroy();
        FmtStr::Val** link = &dest.m_Head;
        for (FmtStr::Val const* cur = src; cur != nullptr; cur = cur->m_Next)
        {
            FmtStr::Val* const node = static_cast<FmtStr::Val*>(malloc(sizeof(FmtStr::Val)));
            if (node != nullptr)
            {
                node->m_Next = cur->m_Next;
                node->value = cur->value; // the raw payload slot, whatever the tag
                node->m_TypeTag = cur->m_TypeTag;
                node->m_Flags = cur->m_Flags;
                if (node->m_TypeTag == FmtStr::TAG_FMT_STR)
                {
                    // A null subtree (VC6 new, hence nothrow) skips the copy.
                    FmtStr* const sub = new (std::nothrow) FmtStr();
                    if (sub != nullptr)
                        *sub = *cur->subtree;
                    node->subtree = sub;
                }
                else if (node->m_TypeTag == FmtStr::TAG_NAV_MARKER)
                {
                    // Filled without a null test.
                    FmtStr::NavMarker* const block = new (std::nothrow) FmtStr::NavMarker;
                    *block = *cur->marker;
                    node->marker = block;
                }
            }
            *link = node;
            link = reinterpret_cast<FmtStr::Val**>(node); // &Node->Next (Next is at +0); null after a failed malloc
        }
    }
}

// FmtStr::FmtStr() is inline in common_text.h and not exported -- see the note on the struct.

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
    CopyFmtStrChain(*this, valueList);
}

FmtStr::~FmtStr()
{
    // FUN_0630e210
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
        CopyFmtStrChain(*this, other.m_Head);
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
        a = a->m_Next;
        b = b->m_Next;
    }
    return a == nullptr && b == nullptr;
}

void FmtStr::Destroy()
{
    // FUN_0630e270. Only the node chain goes; the counters and the mad-lib id stay.
    Val* current = m_Head;
    while (current != nullptr)
    {
        Val* next = current->m_Next;
        if (current->m_TypeTag == FmtStr::TAG_FMT_STR && current->subtree != nullptr)
        {
            FmtStr* subTree = current->subtree;
            subTree->Destroy();
            delete subTree;
        }
        else if (current->m_TypeTag == FmtStr::TAG_NAV_MARKER)
        {
            delete current->marker; // no null test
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
    LinkFmtStrTail(*this, node);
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
    node->m_Flags = m_ValueIndex[KIND_FMT_STR];
    ++m_ValueIndex[KIND_FMT_STR];
    node->subtree = sub;
    node->m_Next = nullptr;
    node->m_TypeTag = FmtStr::TAG_FMT_STR;
    LinkFmtStrTail(*this, node);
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
    node->m_Flags = m_ValueIndex[KIND_NAV_MARKER];
    ++m_ValueIndex[KIND_NAV_MARKER];
    node->m_Next = nullptr;
    node->marker = block;
    node->m_TypeTag = FmtStr::TAG_NAV_MARKER;
    LinkFmtStrTail(*this, node);
}

int FmtStr::AppendVoid(void* data)
{
    // FUN_0630d870: a node straight from a serialized Val, so the flags come from the source
    // and no counter moves. Returns the bytes consumed. Retail quirk kept: a failed malloc
    // returns the Data pointer itself.
    Val* const node = static_cast<Val*>(malloc(sizeof(Val)));
    if (node == nullptr)
        return (int)(std::uintptr_t)data;
    node->m_Next = nullptr;
    int const consumed = node->InitFromVoid(data);
    LinkFmtStrTail(*this, node);
    return consumed;
}

void FmtStr::AppendSystem(const unsigned int& id)
{
    // FUN_0630d980: tag 0x53 'S', counter +0x09.
    AppendValueNode(*this, FmtStr::TAG_SYSTEM, id, m_ValueIndex[KIND_SYSTEM]);
}

void FmtStr::AppendBase(const unsigned int& id)
{
    // FUN_0630d9d0: tag 0x42 'B', counter +0x0A. An id by reference, not a char*.
    AppendValueNode(*this, FmtStr::TAG_BASE, id, m_ValueIndex[KIND_BASE]);
}

void FmtStr::AppendString(unsigned int id)
{
    // FUN_0630da20: tag 0x73 's', counter +0x0B. An IDS id, not a char*.
    AppendValueNode(*this, FmtStr::TAG_STRING, id, m_ValueIndex[KIND_STRING]);
}

void FmtStr::AppendGood(const unsigned int& id)
{
    // FUN_0630da70: tag 0x47 'G', counter +0x0C.
    AppendValueNode(*this, FmtStr::TAG_GOOD, id, m_ValueIndex[KIND_GOOD]);
}

void FmtStr::AppendInt(unsigned int value)
{
    // FUN_0630dac0: tag 0x64 'd', counter +0x0E.
    AppendValueNode(*this, FmtStr::TAG_INT, value, m_ValueIndex[KIND_INT]);
}

void FmtStr::AppendRepInstance(const int& id)
{
    // FUN_0630db10: tag 0x52 'R', counter +0x0F. Signed, unlike its group sibling.
    AppendValueNode(*this, FmtStr::TAG_REP_INSTANCE, id, m_ValueIndex[KIND_REP_INSTANCE]);
}

void FmtStr::AppendRepGroup(const unsigned int& id)
{
    // FUN_0630db60: tag 0x46 'F', counter +0x10.
    AppendValueNode(*this, FmtStr::TAG_REP_GROUP, id, m_ValueIndex[KIND_REP_GROUP]);
}

void FmtStr::AppendZoneID(const unsigned int& id)
{
    // FUN_0630dbb0: tag 0x5A 'Z', counter +0x11.
    AppendValueNode(*this, FmtStr::TAG_ZONE_ID, id, m_ValueIndex[KIND_ZONE_ID]);
}

void FmtStr::AppendSpaceobjID(const unsigned int& id)
{
    // FUN_0630dc00: tag 0x4F 'O', counter +0x12.
    AppendValueNode(*this, FmtStr::TAG_SPACE_OBJ_ID, id, m_ValueIndex[KIND_SPACE_OBJ_ID]);
}

void FmtStr::AppendInstallation(int id)
{
    // FUN_0630dd00: tag 0x49 'I', counter +0x14.
    AppendValueNode(*this, FmtStr::TAG_INSTALLATION, id, m_ValueIndex[KIND_INSTALLATION]);
}

void FmtStr::AppendLoot(int id)
{
    // FUN_0630dd50: tag 0x4C 'L', counter +0x15.
    AppendValueNode(*this, FmtStr::TAG_LOOT, id, m_ValueIndex[KIND_LOOT]);
}

int FmtStr::Flatten(void* dest, unsigned int maxSize) const
{
    // FUN_0630df60. The wire header is {mad-lib id : dword, node count : word}.
    unsigned char* const base = static_cast<unsigned char*>(dest);
    FmtStrFlat* const header = static_cast<FmtStrFlat*>(dest);
    header->madLibID = m_MadLibID;

    unsigned short nodeCount = 0;
    for (Val const* v = m_Head; v != nullptr; v = v->m_Next)
        nodeCount += 1;
    header->nodeCount = nodeCount;

    unsigned char* cursor = base + 6;
    unsigned int remaining = maxSize - 6;
    for (Val const* v = m_Head; v != nullptr; v = v->m_Next)
    {
        FmtValFlat* const rec = reinterpret_cast<FmtValFlat*>(cursor);
        rec->typeTag = v->m_TypeTag;
        rec->flags = v->m_Flags;

        unsigned int written;
        if (v->m_TypeTag == FmtStr::TAG_FMT_STR)
        {
            // The nested flatten gets the same (not reduced) budget; its byte count plus the
            // 3-byte header is this node's size. The subtree is not null-tested.
            written = v->subtree->Flatten(&rec->subtree, remaining) + 3;
        }
        else if (v->m_TypeTag == FmtStr::TAG_NAV_MARKER)
        {
            rec->marker = *v->marker;
            written = 0x17;
        }
        else
        {
            rec->value = v->value;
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
    m_MadLibID = header->madLibID;
    unsigned short const nodeCount = header->nodeCount;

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
            node->m_Next = nullptr;
            step = (std::uintptr_t)node->InitFromVoid(cursor);
        }
        cursor += step;
        *link = node;
        link = reinterpret_cast<Val**>(node); // &Node->Next (Next is at +0)
    }
    return (int)(cursor - base);
}
