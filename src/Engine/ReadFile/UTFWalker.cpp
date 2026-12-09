// UTFWalker: reads the records of a UTF archive in place (either record layout), resolves
// paths and handles, and runs the find slots with the archive's wildcard rules.
//
// Retail: ReadFile.dll.

#include "ReadFileInternal.h"

#include <cstring>
#include <list>
#include <new>

#include "DACOM/CallDacomStricmp.h" // DACOM.DLL!stricmp, the import the retail UTF walker lookups call

// Helpers local to this file.
namespace
{
    // Signed-byte folding also reads the 128 bytes preceding the primary table.
    const unsigned char g_UTFFoldBelowTable[128] = {
        0x62, 0x75, 0x69, 0x6C, 0x64, 0x73, 0x5C, 0x64, 0x61, 0x6C, 0x69, 0x62, 0x73, 0x5C, 0x64, 0x61,
        0x6C, 0x69, 0x62, 0x73, 0x2D, 0x62, 0x75, 0x69, 0x6C, 0x64, 0x5C, 0x62, 0x75, 0x69, 0x6C, 0x64,
        0x5C, 0x53, 0x72, 0x63, 0x5C, 0x44, 0x4F, 0x53, 0x46, 0x69, 0x6C, 0x65, 0x5C, 0x52, 0x65, 0x61,
        0x64, 0x46, 0x69, 0x6C, 0x65, 0x5C, 0x42, 0x61, 0x73, 0x65, 0x55, 0x54, 0x46, 0x2E, 0x63, 0x70,
        0x70, 0x00, 0x00, 0x00, 0x61, 0x74, 0x74, 0x65, 0x6D, 0x70, 0x74, 0x69, 0x6E, 0x67, 0x20, 0x74,
        0x6F, 0x20, 0x63, 0x6C, 0x6F, 0x73, 0x65, 0x20, 0x69, 0x6E, 0x76, 0x61, 0x6C, 0x69, 0x64, 0x20,
        0x68, 0x61, 0x6E, 0x64, 0x6C, 0x65, 0x20, 0x28, 0x25, 0x73, 0x29, 0x00, 0x31, 0x2E, 0x31, 0x31,
        0x5F, 0x49, 0x46, 0x69, 0x6C, 0x65, 0x53, 0x79, 0x73, 0x74, 0x65, 0x6D, 0x00, 0x00, 0x00, 0x00,
    };

    char FoldUTFWildChar(char value)
    {
        const unsigned char byte = (unsigned char)(value);
        if (byte >= 0x80)
            return (char)(g_UTFFoldBelowTable[byte - 0x80]);
        if (byte >= 'A' && byte <= 'Z')
            return (char)(byte + ('a' - 'A'));
        if (byte == '\\')
            return '/';
        return (char)(byte);
    }

    // FUN_06b761a0 (fastcall Name, Pattern) — recursive '*' / '?' matcher (UTF Find, not DOS
    // FindFirst). No argument checks.
    int MatchUTFStarQuestion(const char* name, const char* pattern)
    {
        char patternChar = *pattern;
        for (;;)
        {
            if (patternChar == '*')
            {
                int matched = MatchUTFStarQuestion(name, pattern + 1);
                if (matched != 0 || *name == '\0')
                    return matched;

                while (true)
                {
                    name = name + 1;
                    matched = MatchUTFStarQuestion(name, pattern + 1);
                    if (matched != 0)
                        break;
                    if (*name == '\0')
                        return 0;
                }
                return matched;
            }
            if (patternChar == '\0')
            {
                if (*name == '\0')
                    return 1;
                if (FoldUTFWildChar(patternChar) != FoldUTFWildChar(*name))
                    return 0;
            }
            else if (patternChar != '?')
            {
                if (FoldUTFWildChar(patternChar) != FoldUTFWildChar(*name))
                    return 0;
            }
            else if (*name == '\0')
                return 0;
            patternChar = pattern[1];
            pattern = pattern + 1;
            name = name + 1;
        }
    }

    int MatchUTFWildcard(const char* name, const char* pattern)
    {
        char preparedPattern[264];
        char preparedName[264];
        const char* patternDot = std::strchr(pattern, '.');
        if (patternDot == nullptr)
        {
            CopyPath(preparedPattern, 264, pattern);
            const unsigned long len = (unsigned long)(std::strlen(preparedPattern));
            if (len + 2 < 264)
            {
                preparedPattern[len] = '.';
                preparedPattern[len + 1] = '*';
                preparedPattern[len + 2] = '\0';
            }
        }
        else if (patternDot == pattern)
        {
            preparedPattern[0] = '*';
            CopyPath(preparedPattern + 1, 263, pattern);
        }
        else
            CopyPath(preparedPattern, 264, pattern);

        CopyPath(preparedName, 264, name);
        if (std::strchr(name, '.') == nullptr)
        {
            const unsigned long len = (unsigned long)(std::strlen(preparedName));
            if (len + 1 < 264)
            {
                preparedName[len] = '.';
                preparedName[len + 1] = '\0';
            }
        }
        return MatchUTFStarQuestion(preparedName, preparedPattern);
    }
} // namespace

unsigned long ReadUTFDword(const unsigned char* base, unsigned long offset)
{
    unsigned long value = 0;
    std::memcpy(&value, base + offset, sizeof(value));
    return value;
}

// Helpers local to this file.
namespace
{
    // A packed UTF time (low word = DOS date, high word = DOS time) through
    // DosDateTimeToFileTime, as LAB_06b71e30 and LAB_06b71c70 do; the BOOL result is ignored.
    void UTFPackedToFileTime(unsigned long packed, FILETIME* out)
    {
        DosDateTimeToFileTime((WORD)(packed), (WORD)(packed >> 16), out);
    }

    const char* FindUTFComponentEnd(const char* cursor)
    {
        while (*cursor != '\0')
        {
            if (*cursor == '\\' || *cursor == '/')
                return cursor;
            cursor = cursor + 1;
        }
        return nullptr;
    }
} // namespace

UTFWalker::UTFWalker(bool largeNodes)
    : m_LargeNodes(largeNodes), m_View(nullptr), m_RootHandle(nullptr), m_Strings(nullptr),
      m_FreeCount(0), m_LastError(0)
{
    std::memset(&m_FirstBlock, 0, sizeof(m_FirstBlock));
    std::memset(m_ArchiveTimes, 0, sizeof(m_ArchiveTimes));
}

UTFWalker::~UTFWalker()
{
    while (m_FirstBlock.Next != nullptr)
    {
        UTFFindBlock* block = m_FirstBlock.Next;
        m_FirstBlock.Next = block->Next;
        delete block;
    }
}

bool UTFWalker::InitializeArchiveView(HANDLE file, const void* mapView, unsigned long mapSize)
{
    if (!m_LargeNodes &&
        GetFileTime(file, &m_ArchiveTimes[0], &m_ArchiveTimes[1], &m_ArchiveTimes[2]) == 0)
        return false;
    const unsigned char* header = static_cast<const unsigned char*>(mapView);
    if (header == nullptr || mapSize <= 0x38)
        return false;
    m_View = header;
    if (ReadUTFDword(header, 0x14) != (m_LargeNodes ? 0x2Cu : 0x0Cu))
        return false;
    const unsigned long treeOffset = ReadUTFDword(header, 0x08);
    const unsigned long stringOffset = ReadUTFDword(header, 0x18);
    if (treeOffset >= mapSize || stringOffset >= mapSize)
        return false;
    const unsigned char* tree = header + treeOffset;
    m_RootHandle = AllocHandle(tree);
    m_Strings = reinterpret_cast<const char*>(header + stringOffset);
    return true;
}

int UTFWalker::GetAttributes(const char* path, unsigned long baseValue) const
{
    const unsigned char* node = ResolveBase(baseValue);
    if (node == nullptr)
        return -1;
    node = WalkPath(node, path);
    if (node == nullptr)
        return -1;
    return IsDirectoryRecord(node) ? 0x10 : 0;
}

// Retail: 0x06b717a0
bool UTFWalker::IsValidHandle(unsigned long value) const
{
    if (value == 0xFFFFFFFF)
        return false;
    std::list<UTFHandle>::const_iterator it = m_Handles.begin();
    while (it != m_Handles.end())
    {
        if ((unsigned long)(&*it) == value)
            return true;
        ++it;
    }
    return false;
}

// Retail: 0x06b71790
UTFHandle* UTFWalker::HandleFromValue(unsigned long value)
{
    if (value == 0xFFFFFFFF)
        return nullptr;
    return reinterpret_cast<UTFHandle*>(value);
}

UTFHandle* UTFWalker::Open(const char* path, unsigned long baseValue, unsigned long extra)
{
    const unsigned char* node = nullptr;
    if (extra != 0xFFFFFFFF)
    {
        const UTFFindSlot* slot = SlotFromID(extra);
        if (slot == nullptr || slot->Next == nullptr)
            return nullptr;
        node = slot->Last;
    }
    else
    {
        node = ResolveBase(baseValue);
        if (node != nullptr)
            node = WalkPath(node, path);
    }
    if (node == nullptr)
        return nullptr;
    return AllocHandle(node);
}

// Retail: 0x06b719b0
bool UTFWalker::CloseHandle(UTFHandle* handle)
{
    if (handle != nullptr)
    {
        handle->Node = nullptr;
        m_FreeCount = m_FreeCount + 1;
    }
    return true;
}

int UTFWalker::FindFirst(const char* pattern, WIN32_FIND_DATAA* out, unsigned long baseValue)
{
    const unsigned char* node = nullptr;
    if (baseValue == 0)
        node = m_RootHandle->Node;
    else if (baseValue != 0xFFFFFFFF)
        node = (reinterpret_cast<const UTFHandle*>(baseValue))->Node;

    const char* lastSeparator = nullptr;
    const char* scan = pattern;
    while (*scan != '\0')
    {
        if (IsJoinSeparator(*scan))
            lastSeparator = scan;
        scan = scan + 1;
    }
    const char* mask = pattern;
    if (lastSeparator != nullptr)
    {
        mask = lastSeparator + 1;
        if (lastSeparator != pattern)
        {
            // Named UB: retail copies the directory part without a bound into a
            // 0x104-byte stack buffer; the port cuts it there.
            char directory[0x104];
            size_t length = (size_t)(lastSeparator - pattern);
            if (length > sizeof(directory) - 1)
                length = sizeof(directory) - 1;
            std::memcpy(directory, pattern, length);
            directory[length] = '\0';
            if (node == nullptr)
                node = m_RootHandle->Node;
            if (node != nullptr)
                node = WalkPath(node, directory);
        }
    }
    if (node == nullptr || !IsDirectoryRecord(node))
    {
        m_LastError = ERROR_BAD_PATHNAME;
        return -1;
    }

    const unsigned char* root = m_RootHandle->Node;
    const unsigned char* first = nullptr;
    unsigned long remaining = 0;
    if (m_LargeNodes)
        first = root + ReadUTFDword(node, 0x10);
    else
    {
        // A zero pointer sum returns -1 without setting m_LastError.
        if ((unsigned long)(root) + ReadUTFDword(node, 0x04) == 0)
            return -1;
        first = root + ReadUTFDword(node, 0x04);
        remaining = ReadUTFDword(node, 0x08);
    }

    UTFFindBlock* block = &m_FirstBlock;
    unsigned long index = 0;
    unsigned long slotIndex = 0;
    for (;;)
    {
        slotIndex = 0;
        while (slotIndex < 4 && block->Slots[slotIndex].Next != nullptr)
        {
            slotIndex = slotIndex + 1;
            index = index + 1;
        }
        if (slotIndex < 4)
            break;
        if (block->Next == nullptr)
        {
            UTFFindBlock* added =
                new (std::nothrow) UTFFindBlock{};
            block->Next = added;
            if (added == nullptr)
            {
                m_LastError = ERROR_OUT_OF_STRUCTURES;
                return -1;
            }
        }
        block = block->Next;
    }

    UTFFindSlot* slot = &block->Slots[slotIndex];
    slot->Next = first;
    slot->Last = nullptr;
    std::strncpy(slot->Pattern, mask, 0x104);
    slot->Remaining = remaining;
    const unsigned long id = index + 1;
    if (FindNext(id, out) == 0)
    {
        FindClose(id);
        return -1;
    }
    return (int)(id);
}

int UTFWalker::FindNext(unsigned long id, WIN32_FIND_DATAA* out)
{
    UTFFindSlot* slot = SlotFromID(id);
    if (slot == nullptr || slot->Next == nullptr)
    {
        m_LastError = ERROR_INVALID_HANDLE;
        return 0;
    }
    if (slot->Next == m_RootHandle->Node)
    {
        m_LastError = ERROR_NO_MORE_FILES;
        return 0;
    }
    const char* mask = slot->Pattern;
    const bool all = mask[0] == '*' &&
                      (mask[1] == '\0' ||
                       ReadUTFDword(reinterpret_cast<const unsigned char*>(mask), 0) ==
                           0x002A2E2A);
    if (!all && MatchUTFWildcard(RecordName(slot->Next), mask) == 0)
    {
        for (;;)
        {
            AdvanceSlot(slot);
            if (slot->Next == m_RootHandle->Node)
            {
                m_LastError = ERROR_NO_MORE_FILES;
                return 0;
            }
            if (MatchUTFWildcard(RecordName(slot->Next), mask) != 0)
                break;
        }
    }

    const unsigned char* record = slot->Next;
    if (m_LargeNodes)
    {
        // 06b71d25..06b71d98: raw flags, the packed times, size +0x1c.
        out->dwFileAttributes = ReadUTFDword(record, 0x08);
        UTFPackedToFileTime(ReadUTFDword(record, 0x20), &out->ftCreationTime);
        UTFPackedToFileTime(ReadUTFDword(record, 0x24), &out->ftLastAccessTime);
        UTFPackedToFileTime(ReadUTFDword(record, 0x28), &out->ftLastWriteTime);
        out->nFileSizeHigh = 0;
        out->dwReserved0 = 0;
        out->nFileSizeLow = ReadUTFDword(record, 0x1C);
        out->dwReserved1 = 0;
    }
    else
    {
        // 06b727a9..06b7280d: directory bit << 4, the archive's times, size +8 for
        // files and 0 for directories.
        const bool directory = (ReadUTFDword(record, 0) >> 31) != 0;
        out->dwFileAttributes = directory ? 0x10u : 0u;
        out->ftCreationTime = m_ArchiveTimes[0];
        out->ftLastAccessTime = m_ArchiveTimes[1];
        out->ftLastWriteTime = m_ArchiveTimes[2];
        out->nFileSizeHigh = 0;
        out->nFileSizeLow = directory ? 0 : ReadUTFDword(record, 0x08);
        out->dwReserved0 = 0;
        out->dwReserved1 = 0;
    }
    // Named UB: retail strcpy's the name without a bound; the port stops at MAX_PATH.
    const char* name = RecordName(record);
    unsigned long length = 0;
    while (name[length] != '\0' && length < MAX_PATH - 1)
    {
        out->cFileName[length] = name[length];
        length = length + 1;
    }
    out->cFileName[length] = '\0';
    out->cAlternateFileName[0] = '\0';
    slot->Last = record;
    AdvanceSlot(slot);
    return 1;
}

int UTFWalker::FindClose(unsigned long id)
{
    UTFFindSlot* slot = SlotFromID(id);
    if (slot == nullptr || slot->Next == nullptr)
    {
        m_LastError = ERROR_INVALID_HANDLE;
        return 0;
    }
    slot->Next = nullptr;
    return 1;
}

bool UTFWalker::GetFileTimes(unsigned long handleValue, FILETIME* creation, FILETIME* access,
                  FILETIME* write) const
{
    if (handleValue == 0)
        return false;
    if (!m_LargeNodes)
    {
        if (creation != nullptr)
            *creation = m_ArchiveTimes[0];
        if (access != nullptr)
            *access = m_ArchiveTimes[1];
        if (write != nullptr)
            *write = m_ArchiveTimes[2];
        return true;
    }
    if (handleValue == 0xFFFFFFFF)
        return false;
    const unsigned char* node = (reinterpret_cast<const UTFHandle*>(handleValue))->Node;
    if (node == nullptr)
        return false;
    if (creation != nullptr)
        UTFPackedToFileTime(ReadUTFDword(node, 0x20), creation);
    if (access != nullptr)
        UTFPackedToFileTime(ReadUTFDword(node, 0x24), access);
    if (write != nullptr)
        UTFPackedToFileTime(ReadUTFDword(node, 0x28), write);
    return true;
}

bool UTFWalker::IsDirectoryRecord(const unsigned char* record) const
{
    if (m_LargeNodes)
        return (record[8] & 0x10) != 0;
    return (ReadUTFDword(record, 0) >> 31) != 0;
}

const char* UTFWalker::RecordName(const unsigned char* record) const
{
    if (m_LargeNodes)
        return m_Strings + ReadUTFDword(record, 0x04);
    return m_Strings + (ReadUTFDword(record, 0) & 0x7FFFFFFF) + 4;
}

const unsigned char* UTFWalker::ResolveBase(unsigned long baseValue) const
{
    const unsigned char* node = nullptr;
    if (baseValue != 0 && baseValue != 0xFFFFFFFF)
        node = (reinterpret_cast<const UTFHandle*>(baseValue))->Node;
    if (node == nullptr)
        node = m_RootHandle->Node;
    return node;
}

const unsigned char* UTFWalker::FindChild(const char* name, const unsigned char* directory) const
{
    const unsigned char* root = m_RootHandle->Node;
    if (m_LargeNodes)
    {
        const unsigned char* record = root + ReadUTFDword(directory, 0x10);
        while (record != root)
        {
            if (CallDacomStricmp(name, RecordName(record)) == 0)
                return record;
            record = m_RootHandle->Node + ReadUTFDword(record, 0);
        }
        return nullptr;
    }
    unsigned long offset = ReadUTFDword(directory, 0x04);
    const unsigned long end = offset + ReadUTFDword(directory, 0x08) * 0x0C;
    while (offset < end)
    {
        const unsigned char* record = m_RootHandle->Node + offset;
        if (CallDacomStricmp(name, RecordName(record)) == 0)
            return record;
        offset = offset + 0x0C;
    }
    return nullptr;
}

const unsigned char* UTFWalker::WalkPath(const unsigned char* node, const char* path) const
{
    const char* cursor = path;
    if (*cursor == '\\' || *cursor == '/')
        cursor = cursor + 1;
    if (*cursor == '\0')
        return node;
    char component[0x104];
    for (;;)
    {
        if (!IsDirectoryRecord(node))
            return nullptr;
        const char* end = FindUTFComponentEnd(cursor);
        if (end == nullptr)
            return FindChild(cursor, node);
        size_t length = (size_t)(end - cursor);
        if (length > sizeof(component) - 1)
            length = sizeof(component) - 1;
        std::memcpy(component, cursor, length);
        component[length] = '\0';
        node = FindChild(component, node);
        if (node == nullptr)
            return nullptr;
        cursor = end + 1;
        if (*cursor == '\0')
            return node;
    }
}

UTFHandle* UTFWalker::AllocHandle(const unsigned char* node)
{
    if (m_FreeCount != 0)
    {
        std::list<UTFHandle>::iterator it = m_Handles.begin();
        while (it != m_Handles.end())
        {
            if (it->Node == nullptr)
            {
                m_FreeCount = m_FreeCount - 1;
                it->Node = node;
                it->Position = 0;
                return &*it;
            }
            ++it;
        }
    }
    UTFHandle handle;
    handle.LargeNodes = m_LargeNodes;
    handle.Node = node;
    handle.Position = 0;
    m_Handles.push_back(handle);
    return &m_Handles.back();
}

UTFFindSlot* UTFWalker::SlotFromID(unsigned long id)
{
    unsigned long index = id - 1;
    UTFFindBlock* block = &m_FirstBlock;
    while (index >= 4)
    {
        block = block->Next;
        if (block == nullptr)
            return nullptr;
        index = index - 4;
    }
    return &block->Slots[index];
}

void UTFWalker::AdvanceSlot(UTFFindSlot* slot) const
{
    if (m_LargeNodes)
    {
        slot->Next = m_RootHandle->Node + ReadUTFDword(slot->Next, 0);
        return;
    }
    if (slot->Remaining > 1)
    {
        slot->Remaining = slot->Remaining - 1;
        slot->Next = slot->Next + 0x0C;
        return;
    }
    slot->Next = m_RootHandle->Node;
}
