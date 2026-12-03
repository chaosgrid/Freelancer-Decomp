// The file subsystem: the FileSystem component in its DOS (Win32 directory), UTF (resource
// archive) and MEM (in-memory buffer) forms, and the SearchPath component.
//
// DllMain registers four factories. CDosFileSystem reads Win32 files, CUTFFileSystem walks the
// archive formats (.cmp, .3db, .vms, .txm, .sph ...), CMemFileSystem serves a memory buffer and
// CSearchPathInstance tries a list of roots separated by ';'. The ABI (IFileSystem, ISearchPath,
// IDataBuffer) is src/include/ReadFile/ReadFile.h; the object contracts are in docs/re/readfile.md.
//
// Retail: ReadFile.dll, Src\DOSFile\ReadFile\BaseUTF.cpp (the UTF file system).

#include "ReadFile/ReadFile.h"

#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <io.h>
#include <list>
#include <map>
#include <new>
#include <vector>

#include "DACOM/CallDacomStricmp.h" // DACOM.DLL!stricmp, the import the retail UTF walker lookups call

namespace
{

    const unsigned long READFILE_GENERIC_READ = 0x80000000;
    const unsigned long READFILE_GENERIC_WRITE = 0x40000000;
    const unsigned long READFILE_OPEN_EXISTING = 3;

    class CDosFileSystem;
    CDosFileSystem* g_DosFactory = nullptr; // DAT_06b7a224
    CRITICAL_SECTION* g_DosRootLock = nullptr;
    ICOManager* g_Dacom = nullptr;          // DAT_06b7a220

    int InvokeDosRootLockedCall(unsigned long arg0, unsigned long callback, unsigned long arg1)
    {
        // FUN_06b76410: lock DAT_06b7a224+0x154, stdcall Callback(Arg0, Arg1)
        // unconditionally, unlock, return its result.
        typedef int(__stdcall* FLockedCallFn)(unsigned long, unsigned long);
        EnterCriticalSection(g_DosRootLock);
        const int result = ((FLockedCallFn)(callback))(arg0, arg1);
        LeaveCriticalSection(g_DosRootLock);
        return result;
    }

    void CopyPath(char* dest, unsigned long destChars, const char* source)
    {
        if (dest == nullptr || destChars == 0)
            return;
        dest[0] = '\0';
        if (source == nullptr)
            return;
        std::strncpy(dest, source, destChars - 1);
        dest[destChars - 1] = '\0';
    }

    int CopyClampedPathSuffix(char* out, unsigned long maxChars, const char* source)
    {
        unsigned long count = (unsigned long)(std::strlen(source));
        if (count <= 2)
            count = 2;
        if (count >= maxChars)
            count = maxChars;
        if (count == 0)
            return 0;
        std::memcpy(out, source, count);
        out[count - 1] = '\0';
        return (int)(count - 1);
    }

    // Retail DOS directory CreateInstance (LAB_06b746bf): cache strlen, drop one
    // trailing slash, write '\' there.
    unsigned long SealDirectoryPathPrefix(char* path, unsigned long pathChars)
    {
        if (path == nullptr || pathChars < 2)
            return 0;
        unsigned long len = (unsigned long)(std::strlen(path));
        if (len + 1 >= pathChars)
            len = pathChars - 2;
        if (len > 0 && (path[len - 1] == '\\' || path[len - 1] == '/'))
            len = len - 1;
        path[len] = '\\';
        path[len + 1] = '\0';
        return len;
    }

    bool IsJoinSeparator(char value)
    {
        return value == '\\' || value == '/';
    }

    int JoinRoot(const char* root, const char* rel, char* out, long outChars)
    {
        if (outChars <= 2)
            return 0;

        // Absolute (leading separator or drive colon) -> strncpy.
        if (rel[0] != '\0' && (IsJoinSeparator(rel[0]) || rel[1] == ':'))
        {
            std::strncpy(out, rel, (size_t)(outChars));
            out[outChars - 1] = '\0';
            return 1;
        }

        // Copy Root, failing once OutChars - 1 characters are used.
        long length = 0;
        char value = root[0];
        while (value != '\0')
        {
            if (length >= outChars - 1)
                return 0;
            out[length] = value;
            value = root[length + 1];
            length = length + 1;
        }

        // Ensure one separator after the root (even for an empty root).
        char* cursor = out + length;
        if (cursor == out || !IsJoinSeparator(cursor[-1]))
        {
            *cursor = '\\';
            cursor = cursor + 1;
        }

        // Drop one leading ".\"; every leading ".." pops one directory.
        if (rel[0] == '.')
        {
            if (IsJoinSeparator(rel[1]))
                rel = rel + 2;
            while (rel[0] == '.' && rel[1] == '.')
            {
                if (cursor - out <= 2)
                    return 0;
                cursor = cursor - 2;
                while (!IsJoinSeparator(*cursor))
                {
                    if (cursor == out)
                        return 0;
                    cursor = cursor - 1;
                }
                rel = rel + 2 + (IsJoinSeparator(rel[2]) ? 1 : 0);
            }
        }

        // Ensure the separator again (the pop lands ON one).
        if (cursor == out || !IsJoinSeparator(cursor[-1]))
        {
            *cursor = '\\';
            cursor = cursor + 1;
        }

        // strncpy the tail into what is left, or terminate here.
        const long remaining = (long)((out + outChars) - cursor);
        if (remaining > 1)
        {
            std::strncpy(cursor, rel, (size_t)(remaining));
            out[outChars - 1] = '\0';
            return 1;
        }
        *cursor = '\0';
        return 1;
    }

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

    const unsigned long UTF_MAGIC = 0x20465455; // "UTF "
    const unsigned long UTF_VERSION = 0x101;
    const unsigned long UTF_HEADER_SIZE = 0x38;
    const unsigned long UTF_NODE12 = 0x0C;
    const unsigned long UTF_NODE2C = 0x2C;

    // On-disk UTF header (FUN_06b71190 / FUN_06b714f0 / LAB_06b71f50). Retail ReadFile reads
    // only Magic, Version, TreeOffset, nodeSize, StringOffset and DataOffset; the Unk fields are
    // never touched.
    struct UTFHeader
    {
        unsigned long magic;          // +0x00  0x20465455
        unsigned long version;        // +0x04  0x101
        unsigned long treeOffset;     // +0x08
        unsigned long treeSize; // +0x0C  bytes of the node tree (a multiple of nodeSize)
        unsigned long unk10; // +0x10  never read; 0 in 3034 of 3072 retail UTF files, unpatterned in the rest
        unsigned long nodeSize;       // +0x14  0x0C or 0x2C
        unsigned long stringOffset;   // +0x18
        unsigned long stringSize; // +0x1C  allocated bytes of the name block (DataOffset/TreeOffset - StringOffset)
        unsigned long stringUsedSize; // +0x20  bytes of the name block in use (ends at the last name's NUL)
        unsigned long dataOffset;     // +0x24  IDataBuffer+4 → view; Read uses view[+0x24]
        unsigned long unk28; // +0x28  never read; 0 in 3034 of 3072 retail UTF files
        unsigned long unk2C; // +0x2C  never read; 0 in 3034 of 3072 retail UTF files
        unsigned long fileTimeLow; // +0x30  low dword of the FILETIME the exporter stamped (with +0x34)
        unsigned long fileTimeHigh; // +0x34  high dword of the FILETIME (with +0x30)
    };

    // The UTF archive map: a local of LAB_06b72990 and the object's +4..+0x14 (FUN_06b71420
    // default {-1, 0, 0, 0, 0}).
    struct UTFArchiveMap
    {
        HANDLE file;           // +0x00  -1 when none
        HANDLE mapping;        // +0x04
        void* view;            // +0x08
        unsigned long size;    // +0x0C
        unsigned long pos;     // +0x10
    };

    // FUN_06b72dd0 (thiscall on &Map->Mapping): with a mapping, unmap the view (if any,
    // view and size -> 0) and close the mapping; without one, only view and size -> 0.
    void ReleaseArchiveMapping(UTFArchiveMap* map)
    {
        if (map->mapping != nullptr)
        {
            if (map->view != nullptr)
            {
                UnmapViewOfFile(map->view);
                map->view = nullptr;
                map->size = 0;
            }
            CloseHandle(map->mapping);
            map->mapping = nullptr;
            return;
        }
        map->view = nullptr;
        map->size = 0;
    }

    unsigned long ReadUTFDword(const unsigned char* base, unsigned long offset)
    {
        unsigned long value = 0;
        std::memcpy(&value, base + offset, sizeof(value));
        return value;
    }

    // Handle to an in-place archive record; a null Node marks a released handle.
    struct UTFHandle
    {
        bool m_Node2C;
        const unsigned char* m_Node;   // +0x04
        unsigned long m_Position;      // +0x08

        // Slot 1: 06b73e50 (byte [node+8] >> 4 & 1) / 06b73e90 (node[0] >> 31).
        bool IsDirectory() const
        {
            if (m_Node2C)
                return ((m_Node[8] >> 4) & 1) != 0;
            return (ReadUTFDword(m_Node, 0) >> 31) != 0;
        }

        // Slot 2: 06b73e30 (node +0x1c) / 06b73e70 (node +8).
        unsigned long Size() const
        {
            return ReadUTFDword(m_Node, m_Node2C ? 0x1Cu : 0x08u);
        }

        // Slot 3: 06b73e40 (node +0x10) / 06b73e80 (node +4).
        unsigned long DataOffset() const
        {
            return ReadUTFDword(m_Node, m_Node2C ? 0x10u : 0x04u);
        }
    };

    // Find cursor, matched record, pattern and remaining record count.
    struct UTFFindSlot
    {
        const unsigned char* next;
        const unsigned char* last;
        char pattern[0x108];
        unsigned long remaining;
    };

    // The first block is embedded; the walker owns and zero-initializes appended blocks.
    struct UTFFindBlock
    {
        UTFFindBlock* next;
        UTFFindSlot slots[4];
    };

    static_assert(sizeof(UTFFindSlot) == 0x114, "UTF find-slot extent");
    static_assert(sizeof(UTFFindBlock) == 0x454, "UTF find-block extent");

    struct DosOpenFile
    {
        HANDLE file;
        HANDLE mapping;
        void* view;
        unsigned long size;
        unsigned long pos;
    };

    struct DosMapToken
    {
        DosOpenFile* open;
    };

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

    // Reads either archive record layout in place. Clones borrow their owner's walker.
    class UTFWalker
    {
    public:
        explicit UTFWalker(bool node2CIn)
            : m_Node2C(node2CIn), m_View(nullptr), m_RootHandle(nullptr), m_Strings(nullptr),
              m_FreeCount(0), m_LastError(0)
        {
            std::memset(&m_FirstBlock, 0, sizeof(m_FirstBlock));
            std::memset(m_ArchiveTimes, 0, sizeof(m_ArchiveTimes));
        }

        // Destroy owned find blocks; the handle list releases its own nodes.
        ~UTFWalker()
        {
            while (m_FirstBlock.next != nullptr)
            {
                UTFFindBlock* block = m_FirstBlock.next;
                m_FirstBlock.next = block->next;
                delete block;
            }
        }

        // Slot 0: LAB_06b714c0 ([+8]) / LAB_06b71f40 ([+0xc]).
        UTFHandle* GetRootHandle() const
        {
            return m_RootHandle;
        }

        // Slot 1: LAB_06b714d0: the view (+4), i.e. the archive header.
        const unsigned char* GetView() const
        {
            return m_View;
        }

        // Slot 2: LAB_06b714e0: +0x474.
        unsigned long GetLastError() const
        {
            return m_LastError;
        }

        bool InitializeArchiveView(HANDLE file, const void* mapView, unsigned long mapSize)
        {
            if (!m_Node2C &&
                GetFileTime(file, &m_ArchiveTimes[0], &m_ArchiveTimes[1], &m_ArchiveTimes[2]) == 0)
                return false;
            const unsigned char* header = static_cast<const unsigned char*>(mapView);
            if (header == nullptr || mapSize <= 0x38)
                return false;
            m_View = header;
            if (ReadUTFDword(header, 0x14) != (m_Node2C ? 0x2Cu : 0x0Cu))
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

        // Slot 6: LAB_06b71640 / LAB_06b720f0 (Path, Handle). Directory bit of the record the
        // path names (0x2C: byte [rec+8] & 0x10; 0x0C: bit 31 << 4), -1 when it is missing.
        int GetAttributes(const char* path, unsigned long baseValue) const
        {
            const unsigned char* node = ResolveBase(baseValue);
            if (node == nullptr)
                return -1;
            node = WalkPath(node, path);
            if (node == nullptr)
                return -1;
            return IsDirectoryRecord(node) ? 0x10 : 0;
        }

        // Slot 7: LAB_06b717a0: -1 -> false; true when Value is the address of a handle in the
        // list (released handles included).
        bool IsValidHandle(unsigned long value) const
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

        // Slot 8: LAB_06b71790: -1 -> 0, anything else is taken as a handle address as is.
        static UTFHandle* HandleFromValue(unsigned long value)
        {
            if (value == 0xFFFFFFFF)
                return nullptr;
            return reinterpret_cast<UTFHandle*>(value);
        }

        UTFHandle* Open(const char* path, unsigned long baseValue, unsigned long extra)
        {
            const unsigned char* node = nullptr;
            if (extra != 0xFFFFFFFF)
            {
                const UTFFindSlot* slot = SlotFromID(extra);
                if (slot == nullptr || slot->next == nullptr)
                    return nullptr;
                node = slot->last;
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

        // Slot 10: LAB_06b719b0: a handle's record = 0 and the free count + 1 (no list or
        // double-release test); always true.
        bool CloseHandle(UTFHandle* handle)
        {
            if (handle != nullptr)
            {
                handle->m_Node = nullptr;
                m_FreeCount = m_FreeCount + 1;
            }
            return true;
        }

        int FindFirst(const char* pattern, WIN32_FIND_DATAA* out, unsigned long baseValue)
        {
            const unsigned char* node = nullptr;
            if (baseValue == 0)
                node = m_RootHandle->m_Node;
            else if (baseValue != 0xFFFFFFFF)
                node = (reinterpret_cast<const UTFHandle*>(baseValue))->m_Node;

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
                        node = m_RootHandle->m_Node;
                    if (node != nullptr)
                        node = WalkPath(node, directory);
                }
            }
            if (node == nullptr || !IsDirectoryRecord(node))
            {
                m_LastError = ERROR_BAD_PATHNAME;
                return -1;
            }

            const unsigned char* root = m_RootHandle->m_Node;
            const unsigned char* first = nullptr;
            unsigned long remaining = 0;
            if (m_Node2C)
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
                while (slotIndex < 4 && block->slots[slotIndex].next != nullptr)
                {
                    slotIndex = slotIndex + 1;
                    index = index + 1;
                }
                if (slotIndex < 4)
                    break;
                if (block->next == nullptr)
                {
                    UTFFindBlock* added =
                        new (std::nothrow) UTFFindBlock{};
                    block->next = added;
                    if (added == nullptr)
                    {
                        m_LastError = ERROR_OUT_OF_STRUCTURES;
                        return -1;
                    }
                }
                block = block->next;
            }

            UTFFindSlot* slot = &block->slots[slotIndex];
            slot->next = first;
            slot->last = nullptr;
            std::strncpy(slot->pattern, mask, 0x104);
            slot->remaining = remaining;
            const unsigned long id = index + 1;
            if (FindNext(id, out) == 0)
            {
                FindClose(id);
                return -1;
            }
            return (int)(id);
        }

        int FindNext(unsigned long id, WIN32_FIND_DATAA* out)
        {
            UTFFindSlot* slot = SlotFromID(id);
            if (slot == nullptr || slot->next == nullptr)
            {
                m_LastError = ERROR_INVALID_HANDLE;
                return 0;
            }
            if (slot->next == m_RootHandle->m_Node)
            {
                m_LastError = ERROR_NO_MORE_FILES;
                return 0;
            }
            const char* mask = slot->pattern;
            const bool all = mask[0] == '*' &&
                              (mask[1] == '\0' ||
                               ReadUTFDword(reinterpret_cast<const unsigned char*>(mask), 0) ==
                                   0x002A2E2A);
            if (!all && MatchUTFWildcard(RecordName(slot->next), mask) == 0)
            {
                for (;;)
                {
                    AdvanceSlot(slot);
                    if (slot->next == m_RootHandle->m_Node)
                    {
                        m_LastError = ERROR_NO_MORE_FILES;
                        return 0;
                    }
                    if (MatchUTFWildcard(RecordName(slot->next), mask) != 0)
                        break;
                }
            }

            const unsigned char* record = slot->next;
            if (m_Node2C)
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
            slot->last = record;
            AdvanceSlot(slot);
            return 1;
        }

        // Slot 13: LAB_06b71dd0 (both walkers): no slot or a free one -> 6, 0; else free it, 1.
        int FindClose(unsigned long id)
        {
            UTFFindSlot* slot = SlotFromID(id);
            if (slot == nullptr || slot->next == nullptr)
            {
                m_LastError = ERROR_INVALID_HANDLE;
                return 0;
            }
            slot->next = nullptr;
            return 1;
        }

        bool GetFileTimes(unsigned long handleValue, FILETIME* creation, FILETIME* access,
                          FILETIME* write) const
        {
            if (handleValue == 0)
                return false;
            if (!m_Node2C)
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
            const unsigned char* node = (reinterpret_cast<const UTFHandle*>(handleValue))->m_Node;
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

    private:
        bool IsDirectoryRecord(const unsigned char* record) const
        {
            if (m_Node2C)
                return (record[8] & 0x10) != 0;
            return (ReadUTFDword(record, 0) >> 31) != 0;
        }

        // 0x2C: string block + rec[+4]; 0x0C: string block + (rec[0] & 0x7fffffff) + 4.
        const char* RecordName(const unsigned char* record) const
        {
            if (m_Node2C)
                return m_Strings + ReadUTFDword(record, 0x04);
            return m_Strings + (ReadUTFDword(record, 0) & 0x7FFFFFFF) + 4;
        }

        // The start record of slots 6 and 9: handle 0 and -1 mean the root record, a handle
        // whose record is null (released) falls back to the root record too.
        const unsigned char* ResolveBase(unsigned long baseValue) const
        {
            const unsigned char* node = nullptr;
            if (baseValue != 0 && baseValue != 0xFFFFFFFF)
                node = (reinterpret_cast<const UTFHandle*>(baseValue))->m_Node;
            if (node == nullptr)
                node = m_RootHandle->m_Node;
            return node;
        }

        const unsigned char* FindChild(const char* name, const unsigned char* directory) const
        {
            const unsigned char* root = m_RootHandle->m_Node;
            if (m_Node2C)
            {
                const unsigned char* record = root + ReadUTFDword(directory, 0x10);
                while (record != root)
                {
                    if (CallDacomStricmp(name, RecordName(record)) == 0)
                        return record;
                    record = m_RootHandle->m_Node + ReadUTFDword(record, 0);
                }
                return nullptr;
            }
            unsigned long offset = ReadUTFDword(directory, 0x04);
            const unsigned long end = offset + ReadUTFDword(directory, 0x08) * 0x0C;
            while (offset < end)
            {
                const unsigned char* record = m_RootHandle->m_Node + offset;
                if (CallDacomStricmp(name, RecordName(record)) == 0)
                    return record;
                offset = offset + 0x0C;
            }
            return nullptr;
        }

        const unsigned char* WalkPath(const unsigned char* node, const char* path) const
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

        UTFHandle* AllocHandle(const unsigned char* node)
        {
            if (m_FreeCount != 0)
            {
                std::list<UTFHandle>::iterator it = m_Handles.begin();
                while (it != m_Handles.end())
                {
                    if (it->m_Node == nullptr)
                    {
                        m_FreeCount = m_FreeCount - 1;
                        it->m_Node = node;
                        it->m_Position = 0;
                        return &*it;
                    }
                    ++it;
                }
            }
            UTFHandle handle;
            handle.m_Node2C = m_Node2C;
            handle.m_Node = node;
            handle.m_Position = 0;
            m_Handles.push_back(handle);
            return &m_Handles.back();
        }

        // FUN_06b73ea0 and its inline copies: id - 1 (unsigned) walks one block per 4; a chain
        // that ends first gives null (id 0 runs off the chain).
        UTFFindSlot* SlotFromID(unsigned long id)
        {
            unsigned long index = id - 1;
            UTFFindBlock* block = &m_FirstBlock;
            while (index >= 4)
            {
                block = block->next;
                if (block == nullptr)
                    return nullptr;
                index = index - 4;
            }
            return &block->slots[index];
        }

        void AdvanceSlot(UTFFindSlot* slot) const
        {
            if (m_Node2C)
            {
                slot->next = m_RootHandle->m_Node + ReadUTFDword(slot->next, 0);
                return;
            }
            if (slot->remaining > 1)
            {
                slot->remaining = slot->remaining - 1;
                slot->next = slot->next + 0x0C;
                return;
            }
            slot->next = m_RootHandle->m_Node;
        }

        bool m_Node2C;
        const unsigned char* m_View;        // +0x04
        UTFHandle* m_RootHandle;           // +0x08 (0x2C) / +0x0C (0x0C)
        const char* m_Strings;              // +0x0C (0x2C) / +0x08 (0x0C)
        std::list<UTFHandle> m_Handles;    // +0x10 (list, count +0x18)
        unsigned long m_FreeCount;          // +0x1C
        UTFFindBlock m_FirstBlock;         // +0x20
        unsigned long m_LastError;          // +0x474
        FILETIME m_ArchiveTimes[3];         // +0x478 / +0x480 / +0x488 (0x0C walker only)
    };

    class CNamedFactory : public IComponentFactory
    {
    public:
        explicit CNamedFactory(const char* registeredName)
            : m_Name(registeredName), m_RefCount(1)
        {
        }

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            *out = nullptr;
            if (std::strcmp(Iids::g_ComponentFactory, iid) != 0)
                return GR_INTERFACE_UNSUPPORTED;
            IComponentFactory* face = this;
            *out = face;
            face->AddRef();
            return GR_OK;
        }

        unsigned long DACOM_API AddRef() override
        {
            m_RefCount = m_RefCount + 1;
            return m_RefCount;
        }

        unsigned long DACOM_API Release() override
        {
            if (m_RefCount != 0)
                m_RefCount = m_RefCount - 1;
            const unsigned long remaining = m_RefCount;
            if (remaining == 0)
            {
                m_RefCount = 1;
                delete this;
                return 0;
            }
            return remaining;
        }

        virtual ~CNamedFactory() {}

        const char* m_Name;
        unsigned long m_RefCount;
    };

    class CFileSystemBase : public IFileSystem
    {
    public:
        CFileSystemBase() : m_RefCount(1), m_NestedChild(nullptr), m_PathPrefix(0)
        {
            std::memset(m_RootPath, 0, sizeof(m_RootPath));
            m_FileHandle = INVALID_HANDLE_VALUE;
            m_MappingHandle = nullptr;
            m_MappedView = nullptr;
            m_MappedSize = 0;
            m_MappedPos = 0;
            m_LastError = 0;
            m_AccessFlags = 0;
            m_FileInstance = 0;
            InitializeCriticalSection(&m_Lock);
        }

        virtual ~CFileSystemBase()
        {
            CloseMappedFile();
            DeleteCriticalSection(&m_Lock);
        }

        void AttachNestedChild(IFileSystem* child)
        {
            if (m_NestedChild == child)
                return;
            if (m_NestedChild != nullptr)
            {
                m_NestedChild->Release();
                m_NestedChild = nullptr;
            }
            m_NestedChild = child;
            if (m_NestedChild != nullptr)
                m_NestedChild->AddRef();
        }

        unsigned long NestedHandle(unsigned long handle) const
        {
            if (handle != 0)
                return handle;
            return (unsigned long)(m_FileHandle);
        }

        void CopyNestedLastError()
        {
            if (m_NestedChild != nullptr)
                m_LastError = (unsigned long)(m_NestedChild->GetFileSystemError());
            else
                m_LastError = GetLastError();
        }

        // LAB_06b74060 (UTF, table 06b79204) / LAB_06b770a0 (DOS, table 06b792c0): one-entry
        // {"1.11_IFileSystem", 0} table; hit -> AddRef + *Out = this; miss -> *Out = 0, -3.
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            if (std::strcmp(Iids::g_FileSystem, iid) != 0)
            {
                *out = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            IFileSystem* face = this;
            face->AddRef();
            *out = face;
            return GR_OK;
        }

        unsigned long DACOM_API AddRef() override
        {
            m_RefCount = m_RefCount + 1;
            return m_RefCount;
        }

        unsigned long DACOM_API Release() override
        {
            if (m_RefCount != 0)
                m_RefCount = m_RefCount - 1;
            const unsigned long remaining = m_RefCount;
            if (remaining == 0)
            {
                m_RefCount = 1;
                delete this;
                return 0;
            }
            return remaining;
        }

        int DACOM_API CloseFile(unsigned long handle) override
        {
            const unsigned long current = (unsigned long)(m_FileHandle);
            if (handle == 0 || handle == current)
            {
                m_LastError = ERROR_INVALID_HANDLE;
                return 0;
            }
            if (m_NestedChild != nullptr)
            {
                const int result = m_NestedChild->CloseFile(handle);
                if (result == 0)
                    m_LastError = (unsigned long)(m_NestedChild->GetFileSystemError());
                return result;
            }
            if (DropMapToken(handle) != 0)
                return 1;
            DosOpenFile* open = FindOpenFile(handle);
            if (open == nullptr)
            {
                m_LastError = ERROR_INVALID_HANDLE;
                return 0;
            }
            CloseOneOpenFile(handle);
            return 1;
        }

        int DACOM_API Read(unsigned long handle, void* buffer, unsigned long size,
                           unsigned long* bytesRead, unsigned long extra) override
        {
            if (m_NestedChild != nullptr)
            {
                const int result =
                    m_NestedChild->Read(NestedHandle(handle), buffer, size, bytesRead, extra);
                if (result == 0)
                    m_LastError = (unsigned long)(m_NestedChild->GetFileSystemError());
                return result;
            }
            DosOpenFile* open = FindOpenFile(handle);
            if (open == nullptr)
                return (int)(size);
            unsigned long got = 0;
            if (open->view != nullptr)
            {
                if (open->pos < open->size)
                {
                    got = size;
                    if (got > open->size - open->pos)
                        got = open->size - open->pos;
                    std::memcpy(buffer, static_cast<const char*>(open->view) + open->pos, got);
                    open->pos = open->pos + got;
                }
            }
            else
            {
                DWORD readCount = size;
                if (ReadFile(open->file, buffer, size, &readCount, nullptr) != 0)
                    got = readCount;
            }
            *bytesRead = got;
            if (got != size)
            {
                m_LastError = 0xFFFFFFFF;
                return 0;
            }
            return 1;
        }

        // DOS LAB_06b75e70 / UTF LAB_06b73d50: m_LastError=5, return 0.
        int DACOM_API Write(unsigned long, const void*, unsigned long, unsigned long*,
                             const void*) override
        {
            m_LastError = ERROR_ACCESS_DENIED;
            return 0;
        }
        // DOS LAB_06b75e90 / UTF LAB_06b73d40: m_LastError=5, return 0.
        int DACOM_API GetOverlappedResult(unsigned long, unsigned long, unsigned long, unsigned long) override
        {
            m_LastError = ERROR_ACCESS_DENIED;
            return 0;
        }
        int DACOM_API SeekFile(unsigned long handle, unsigned long offLow, unsigned long* offHighOut,
                             unsigned long origin) override
        {
            if (m_NestedChild != nullptr)
            {
                const int result = m_NestedChild->SeekFile(NestedHandle(handle), offLow, offHighOut, origin);
                if (result == -1)
                    m_LastError = (unsigned long)(m_NestedChild->GetFileSystemError());
                return result;
            }
            unsigned long* highPtr = offHighOut;
            unsigned long high = 0;
            if (highPtr != nullptr)
                high = *highPtr;
            else if ((long)(offLow) < 0)
                high = 0xFFFFFFFF;
            unsigned long long target = ((unsigned long long)(high) << 32) | offLow;
            if (origin == FILE_CURRENT)
            {
                unsigned long currentHigh = 0;
                const unsigned long currentLow = (unsigned long)(
                    GetFilePosition(handle, &currentHigh));
                target = target + (((unsigned long long)(currentHigh) << 32) | currentLow);
            }
            else if (origin == FILE_END)
            {
                // Retail reads the high dword from an uninitialised stack slot that only a
                // successful GetFileSize writes; the port starts it at 0.
                unsigned long sizeHigh = 0;
                const unsigned long sizeLow =
                    GetSize(handle, &sizeHigh);
                target = (((unsigned long long)(sizeHigh) << 32) | sizeLow) - target;
            }
            const unsigned long newLow = (unsigned long)(target);
            const unsigned long newHigh = (unsigned long)(target >> 32);

            DosOpenFile* open = FindOpenFile(handle);
            if (open == nullptr || open->view == nullptr)
            {
                m_LastError = 0xFFFFFFFF;
                return -1;
            }
            open->pos = newLow;
            if (newLow == 0xFFFFFFFF)
            {
                m_LastError = 0xFFFFFFFF;
                return -1;
            }
            if (highPtr != nullptr)
                *highPtr = newHigh;
            return (int)(newLow);
        }
        // DOS LAB_06b75e50: m_LastError=5, return 0 (UTF and MEM override).
        int DACOM_API SetEndOfFile(unsigned long) override
        {
            m_LastError = ERROR_ACCESS_DENIED;
            return 0;
        }

        unsigned long DACOM_API GetSize(unsigned long handle, unsigned long* highOut) override
        {
            unsigned long result = 0;
            if (m_NestedChild != nullptr)
                result = m_NestedChild->GetSize(NestedHandle(handle), highOut);
            else
                result = GetFileSize((HANDLE)(NestedHandle(handle)),
                                     highOut);
            if (result == 0xFFFFFFFF)
                CopyNestedLastError();
            return result;
        }
        int DACOM_API LockFileRegion(unsigned long, unsigned long, unsigned long, unsigned long,
                             unsigned long) override
        {
            m_LastError = ERROR_ACCESS_DENIED;
            return 1;
        }
        int DACOM_API UnlockFileRegion(unsigned long, unsigned long, unsigned long, unsigned long,
                             unsigned long) override
        {
            m_LastError = ERROR_ACCESS_DENIED;
            return 1;
        }
        int DACOM_API GetFileTimes(unsigned long handle, FILETIME* creationOut, FILETIME* accessOut,
                             FILETIME* writeOut) override
        {
            int result = 0;
            if (m_NestedChild != nullptr)
                result = m_NestedChild->GetFileTimes(NestedHandle(handle), creationOut, accessOut, writeOut);
            else
                result = GetFileTime((HANDLE)(NestedHandle(handle)),
                                     creationOut,
                                     accessOut,
                                     writeOut);
            if (result == 0)
                CopyNestedLastError();
            return result;
        }
        // DOS LAB_06b75e90 / UTF LAB_06b73d40: m_LastError=5, return 0.
        int DACOM_API SetFileTimes(unsigned long, unsigned long, unsigned long, unsigned long) override
        {
            m_LastError = ERROR_ACCESS_DENIED;
            return 0;
        }
        int DACOM_API CreateMapping(unsigned long fileKey, unsigned long a2, unsigned long a3, unsigned long a4,
                             unsigned long a5, unsigned long a6) override
        {
            if (m_NestedChild != nullptr)
            {
                const int result = m_NestedChild->CreateMapping(NestedHandle(fileKey), a2, a3, a4, a5, a6);
                if (result == 0)
                    m_LastError = (unsigned long)(m_NestedChild->GetFileSystemError());
                return result;
            }
            if ((m_AccessFlags & READFILE_GENERIC_WRITE) != 0)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return 0;
            }
            DosOpenFile* open = FindOpenFile(fileKey);
            if (open == nullptr)
            {
                m_LastError = ERROR_INVALID_HANDLE;
                return 0;
            }
            DosMapToken* token = new DosMapToken();
            token->open = open;
            m_MapTokens.push_back(token);
            return (int)(token);
        }
        int DACOM_API MapFileView(unsigned long token, unsigned long access, unsigned long a3,
                             unsigned long offLow, unsigned long byteCount) override
        {
            if (m_NestedChild != nullptr)
            {
                const int result = m_NestedChild->MapFileView(token, access, a3, offLow, byteCount);
                if (result == 0)
                    CopyNestedLastError();
                return result;
            }
            if (access != FILE_MAP_READ)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return 0;
            }
            DosMapToken* found = nullptr;
            const unsigned long count = (unsigned long)(m_MapTokens.size());
            for (unsigned long index = 0; index < count; ++index)
            {
                if ((unsigned long)(m_MapTokens[index]) == token)
                {
                    found = m_MapTokens[index];
                    break;
                }
            }
            if (found == nullptr)
            {
                m_LastError = ERROR_INVALID_HANDLE;
                return -1;
            }
            DosOpenFile* open = found->open;
            if (open == nullptr)
            {
                m_LastError = ERROR_INVALID_HANDLE;
                return 0;
            }
            if (open->view == nullptr)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return 0;
            }
            if (byteCount > open->size - offLow)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return 0;
            }
            return (int)(static_cast<char*>(open->view) + offLow);
        }

        // DOS LAB_06b75350: always 1. Does not UnmapViewOfFile.
        int DACOM_API UnmapFileView(unsigned long) override
        {
            return 1;
        }
        int DACOM_API FindFirst(const char*, WIN32_FIND_DATAA*) override
        {
            return -1;
        }
        int DACOM_API FindNext(unsigned long, WIN32_FIND_DATAA*) override
        {
            return 0;
        }
        int DACOM_API FindClose(unsigned long) override
        {
            return 0;
        }
        // DOS LAB_06b75ef0 / UTF LAB_06b73d20: m_LastError=5, return 0.
        int DACOM_API CreateNode(const char*, unsigned long) override
        {
            m_LastError = ERROR_ACCESS_DENIED;
            return 0;
        }
        // DOS LAB_06b75e50 / UTF LAB_06b73d10: m_LastError=5, return 0.
        int DACOM_API RemoveNode(unsigned long) override
        {
            m_LastError = ERROR_ACCESS_DENIED;
            return 0;
        }

        int DACOM_API GetCurrentPath(unsigned long maxChars, char* out) override
        {
            if (m_FileInstance != 0)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return 0;
            }
            const int copied = CopyClampedPathSuffix(out, maxChars, m_RootPath + m_PathPrefix);
            if (copied != 0)
                return copied;
            if (m_NestedChild != nullptr)
            {
                m_LastError = (unsigned long)(m_NestedChild->GetFileSystemError());
                return 0;
            }
            m_LastError = GetLastError();
            return 0;
        }

        int DACOM_API OpenNode(const char* name) override
        {
            if (m_FileInstance != 0)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return 0;
            }
            char resolved[0x105];
            if (JoinRoot(m_RootPath, name, resolved, 0x104) == 0)
            {
                m_LastError = ERROR_BAD_PATHNAME;
                return 0;
            }
            const DWORD attr = GetFileAttributesA(resolved);
            if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY) == 0)
            {
                m_LastError = ERROR_BAD_PATHNAME;
                return 0;
            }
            // Len >= 1: a successful join always holds one character.
            const size_t len = std::strlen(resolved);
            std::memcpy(m_RootPath, resolved, len + 1);
            if (!IsJoinSeparator(m_RootPath[len - 1]))
            {
                m_RootPath[len] = '\\';
                m_RootPath[len + 1] = '\0';
            }
            return 1;
        }

        // DOS LAB_06b75e50 / UTF LAB_06b73d10: m_LastError=5, return 0.
        int DACOM_API RemoveFile(unsigned long) override
        {
            m_LastError = ERROR_ACCESS_DENIED;
            return 0;
        }
        // DOS LAB_06b75ed0 / UTF LAB_06b73d30: m_LastError=5, return 0.
        int DACOM_API CopyFileTo(unsigned long, unsigned long, unsigned long) override
        {
            m_LastError = ERROR_ACCESS_DENIED;
            return 0;
        }
        // DOS LAB_06b75ef0 / UTF LAB_06b73d20: m_LastError=5, return 0.
        int DACOM_API MoveFileTo(unsigned long, unsigned long) override
        {
            m_LastError = ERROR_ACCESS_DENIED;
            return 0;
        }
        int DACOM_API GetPathAttributes(const char* relPath) override
        {
            const char* name = relPath;
            if (m_FileInstance != 0 || name == nullptr)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return 0;
            }
            char resolved[0x105];
            if (JoinRoot(m_RootPath, name, resolved, 0x104) == 0)
            {
                m_LastError = ERROR_BAD_PATHNAME;
                return 0;
            }
            const DWORD attr = GetFileAttributesA(resolved);
            if (attr == INVALID_FILE_ATTRIBUTES)
                CopyNestedLastError();
            return (int)(attr);
        }
        // DOS LAB_06b75ef0 / UTF LAB_06b73d20: m_LastError=5, return 0.
        int DACOM_API SetPathAttributes(unsigned long, unsigned long) override
        {
            m_LastError = ERROR_ACCESS_DENIED;
            return 0;
        }
        int DACOM_API GetFileSystemError() override
        {
            return (int)(m_LastError);
        }
        int DACOM_API OpenByDesc(FileSystemDesc* desc) override
        {
            if (desc == nullptr)
                return (int)((unsigned long)(m_FileHandle));
            if (m_FileInstance != 0 || desc->m_Path == nullptr)
            {
                m_LastError = ERROR_FILE_NOT_FOUND;
                return -1;
            }

            char resolved[0x105];
            if (JoinRoot(m_RootPath, desc->m_Path, resolved, 0x104) == 0)
            {
                m_LastError = ERROR_FILE_NOT_FOUND;
                return -1;
            }
            const DWORD attr = GetFileAttributesA(resolved);
            if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY) != 0)
            {
                m_LastError = ERROR_FILE_NOT_FOUND;
                return -1;
            }
            const HANDLE opened = InsertWin32File(resolved, desc);
            if (opened == INVALID_HANDLE_VALUE)
            {
                m_LastError = ERROR_FILE_NOT_FOUND;
                return -1;
            }
            return (int)((unsigned long)(opened));
        }
        int DACOM_API GetFilePosition(unsigned long handle, unsigned long* highOut) override
        {
            if (m_NestedChild != nullptr)
                return m_NestedChild->GetFilePosition(NestedHandle(handle), highOut);
            if (highOut != 0)
                *highOut = 0;
            DosOpenFile* open = FindOpenFile(handle);
            if (open == nullptr || open->view == nullptr)
            {
                m_LastError = 0xFFFFFFFF;
                return -1;
            }
            return (int)(open->pos);
        }

        void DACOM_API GetFileSysPath(char* out, unsigned long maxChars) override
        {
            long count = (long)(std::strlen(m_RootPath)) + 1;
            if ((long)(maxChars) < count)
                count = (long)(maxChars);
            if (count <= 0 || out == nullptr)
                return;
            std::memcpy(out, m_RootPath, (size_t)(count));
            if (m_PathPrefix != 0 && count > (long)(m_PathPrefix))
            {
                out[m_PathPrefix] = '\0';
                return;
            }
            out[count - 1] = '\0';
        }
        int DACOM_API GetAccessFlags() override
        {
            return (int)(m_AccessFlags);
        }
        // DOS LAB_06b75e20: *Out = +0x120 (no Out check), AddRef it when set, return 0.
        int DACOM_API GetParentFileSystem(IFileSystem** out) override
        {
            *out = m_NestedChild;
            if (m_NestedChild != nullptr)
                m_NestedChild->AddRef();
            return 0;
        }
        int DACOM_API FailOperation90(unsigned long, unsigned long) override
        {
            // LAB_06b776a0: always fails.
            return (int)(0xFFFFFFFF);
        }
        int DACOM_API FailOperation94(unsigned long, unsigned long) override
        {
            // LAB_06b776a0 (shared with FailOperation90).
            return (int)(0xFFFFFFFF);
        }
        int DACOM_API FailOperation98(unsigned long, unsigned long, unsigned long, unsigned long,
                             unsigned long) override
        {
            // LAB_06b776b0: always fails.
            return (int)(0xFFFFFFFF);
        }
        int DACOM_API FailOperation9C(unsigned long, unsigned long, unsigned long, unsigned long,
                             unsigned long) override
        {
            // LAB_06b776b0 (shared with FailOperation98).
            return (int)(0xFFFFFFFF);
        }
        int DACOM_API InvokeLockedCallback(unsigned long arg0, unsigned long callback, unsigned long arg1) override
        {
            if (m_NestedChild != nullptr)
                return m_NestedChild->InvokeLockedCallback(arg0, callback, arg1);
            typedef int(__stdcall* FLockedCallFn)(unsigned long, unsigned long);
            EnterCriticalSection(&m_Lock);
            const int result = ((FLockedCallFn)(callback))(arg0, arg1);
            LeaveCriticalSection(&m_Lock);
            return result;
        }
        int DACOM_API ResolvePath(char* dest, const char* src, unsigned long destChars) override
        {
            return JoinRoot(m_RootPath + m_PathPrefix, src,
                            dest, (long)(destChars));
        }

        void CloseMappedFile()
        {
            if (m_NestedChild != nullptr)
            {
                m_NestedChild->CloseFile(NestedHandle(0));
                m_NestedChild->Release();
                m_NestedChild->Release();
                m_NestedChild = nullptr;
            }
            else
            {
                if (static_cast<const void*>(this) == static_cast<const void*>(g_DosFactory))
                {
                    g_DosRootLock = nullptr;
                    g_DosFactory = nullptr;
                }
                CloseAllOpenFiles();
            }
            m_FileHandle = INVALID_HANDLE_VALUE;
            m_MappingHandle = nullptr;
            m_MappedView = nullptr;
            m_MappedSize = 0;
            m_MappedPos = 0;
        }

        HANDLE InsertWin32File(const char* path, const FileSystemDesc* desc)
        {
            const HANDLE file = CreateFileA(path, desc->m_Access, desc->m_ShareMode,
                                            (LPSECURITY_ATTRIBUTES)(desc->m_Security),
                                            desc->m_Creation, desc->m_Flags,
                                            (HANDLE)(desc->m_TemplateFile));
            if (file == INVALID_HANDLE_VALUE)
                return INVALID_HANDLE_VALUE;

            const unsigned long key = (unsigned long)(file);
            if (m_OpenFiles.find(key) != m_OpenFiles.end())
                return INVALID_HANDLE_VALUE;
            DosOpenFile* open = new DosOpenFile();
            open->file = file;
            open->mapping = nullptr;
            open->view = nullptr;
            open->size = 0;
            open->pos = 0;
            m_OpenFiles[key] = open;
            if (file == nullptr)
                return file;

            open->mapping = CreateFileMappingA(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
            if (open->mapping != nullptr)
            {
                open->size = GetFileSize(file, nullptr);
                open->view = MapViewOfFile(open->mapping, FILE_MAP_READ, 0, 0, open->size);
                open->pos = 0;
            }
            return file;
        }

        bool OpenWin32File(const char* path, const FileSystemDesc* desc)
        {
            const HANDLE opened = InsertWin32File(path, desc);
            if (opened == INVALID_HANDLE_VALUE)
                return false;
            AdoptCurrentFile(opened);
            return true;
        }

        DosOpenFile* FindOpenFile(unsigned long handle)
        {
            unsigned long key = handle;
            if (key == 0)
                key = (unsigned long)(m_FileHandle);
            if (key == 0 || key == 0xFFFFFFFF)
                return nullptr;
            std::map<unsigned long, DosOpenFile*>::iterator it = m_OpenFiles.find(key);
            if (it == m_OpenFiles.end())
                return nullptr;
            return it->second;
        }

        void AdoptCurrentFile(HANDLE opened)
        {
            m_FileHandle = opened;
            DosOpenFile* open = FindOpenFile((unsigned long)(opened));
            if (open == nullptr)
            {
                m_MappingHandle = nullptr;
                m_MappedView = nullptr;
                m_MappedSize = 0;
                m_MappedPos = 0;
                return;
            }
            SyncCurrentFromOpen(open);
        }

        void SyncCurrentFromOpen(const DosOpenFile* open)
        {
            if (open == nullptr || open->file != m_FileHandle)
                return;
            m_MappingHandle = open->mapping;
            m_MappedView = open->view;
            m_MappedSize = open->size;
            m_MappedPos = open->pos;
        }

        int DropMapToken(unsigned long token)
        {
            const unsigned long count = (unsigned long)(m_MapTokens.size());
            for (unsigned long index = 0; index < count; ++index)
            {
                if ((unsigned long)(m_MapTokens[index]) == token)
                {
                    delete m_MapTokens[index];
                    m_MapTokens.erase(m_MapTokens.begin() + (int)(index));
                    return 1;
                }
            }
            return 0;
        }

        void ReleaseOpenFile(DosOpenFile* open)
        {
            if (open == nullptr)
                return;
            if (open->view != nullptr)
            {
                UnmapViewOfFile(open->view);
                open->view = nullptr;
            }
            open->size = 0;
            open->pos = 0;
            if (open->mapping != nullptr)
            {
                CloseHandle(open->mapping);
                open->mapping = nullptr;
            }
            if (open->file != INVALID_HANDLE_VALUE)
            {
                CloseHandle(open->file);
                open->file = INVALID_HANDLE_VALUE;
            }
            delete open;
        }

        void DetachTokensFromOpen(const DosOpenFile* open)
        {
            const unsigned long count = (unsigned long)(m_MapTokens.size());
            for (unsigned long index = 0; index < count; ++index)
            {
                if (m_MapTokens[index]->open == open)
                    m_MapTokens[index]->open = nullptr;
            }
        }

        // The hit path of FUN_06b74bf0. CloseFile has already rejected
        // the current handle +0x130, so the entry is never the current file.
        void CloseOneOpenFile(unsigned long handle)
        {
            std::map<unsigned long, DosOpenFile*>::iterator it = m_OpenFiles.find(handle);
            if (it == m_OpenFiles.end())
                return;
            DosOpenFile* open = it->second;
            DetachTokensFromOpen(open);
            m_OpenFiles.erase(it);
            ReleaseOpenFile(open);
        }

        void CloseAllOpenFiles()
        {
            const unsigned long tokenCount = (unsigned long)(m_MapTokens.size());
            for (unsigned long index = 0; index < tokenCount; ++index)
                delete m_MapTokens[index];
            m_MapTokens.clear();

            std::map<unsigned long, DosOpenFile*>::iterator it = m_OpenFiles.begin();
            while (it != m_OpenFiles.end())
            {
                ReleaseOpenFile(it->second);
                it = m_OpenFiles.erase(it);
            }
        }

        unsigned long m_RefCount;
        char m_RootPath[264];
        IFileSystem* m_NestedChild;
        unsigned long m_PathPrefix;
        CRITICAL_SECTION m_Lock;
        HANDLE m_FileHandle;
        HANDLE m_MappingHandle;
        void* m_MappedView;
        unsigned long m_MappedSize;
        unsigned long m_MappedPos;
        unsigned long m_LastError;
        unsigned long m_AccessFlags;
        // Retail DOS +0x128: 1 once this instance is bound to one file (or to a nested
        // parent file); CDosFileSystem::CreateInstance refuses to run on such an instance.
        unsigned long m_FileInstance;
        std::map<unsigned long, DosOpenFile*> m_OpenFiles;
        std::vector<DosMapToken*> m_MapTokens;
    };

    class CDosFileSystem final : public CFileSystemBase
    {
    public:
        // FUN_06b74b20 (DOS part): a fresh instance's root is "\".
        CDosFileSystem()
        {
            m_RootPath[0] = '\\';
            m_RootPath[1] = '\0';
        }

        // LAB_06b74470. Single exit: *Instance = Created; every early failure leaves Created = 0.
        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override
        {
            FileSystemDesc* fsDesc = reinterpret_cast<FileSystemDesc*>(desc);
            Genresult result = GR_OK;
            void* created = nullptr;

            // Retail compares 0xB bytes, which equals strcmp.
            if ((fsDesc->m_Size != offsetof(FileSystemDesc, m_MemBuffer) && fsDesc->m_Size != offsetof(FileSystemDesc, m_FindHandle)) ||
                std::strcmp(fsDesc->m_ComponentName, "FileSystem") != 0)
                result = GR_INTERFACE_UNSUPPORTED;
            // Only a null Path pointer is refused; "" resolves against the root.
            else if (fsDesc->m_Path == nullptr)
                result = GR_GENERIC;
            else if (fsDesc->m_Access != READFILE_GENERIC_READ || fsDesc->m_Creation != READFILE_OPEN_EXISTING)
                result = GR_GENERIC;
            // An instance already bound to a file cannot create.
            else if (m_FileInstance != 0)
                result = GR_GENERIC;
            else if (this == g_DosFactory)
                result = CreateOnSingleton(fsDesc, &created);
            else if (fsDesc->m_Parent != nullptr)
                result = GR_GENERIC;
            else
                result = CreateRelative(desc, &created);

            *instance = created;
            return result;
        }

    private:
        void AdoptDirectoryRoot(const char* path)
        {
            CopyPath(m_RootPath, 264, path);
            m_PathPrefix = SealDirectoryPathPrefix(m_RootPath, 264);
        }

        Genresult CreateOnSingleton(FileSystemDesc* fsDesc, void** created)
        {
            CDosFileSystem* child = new (std::nothrow) CDosFileSystem();
            *created = (child != nullptr) ? static_cast<IFileSystem*>(child) : nullptr;

            if (fsDesc->m_Parent != nullptr)
            {
                // Retail (06B7484C) uses the child without a null test and writes the path to
                // the singleton (06B748A8 lea [ebx+0Dh]); the port tests the child and gives it
                // the path.
                if (child == nullptr)
                    return GR_GENERIC;
                child->AttachNestedChild(static_cast<IFileSystem*>(fsDesc->m_Parent));
                child->m_FileHandle = (HANDLE)(fsDesc->m_Extra);
                child->m_FileInstance = 1;
                child->m_AccessFlags = fsDesc->m_Access;
                std::strncpy(child->m_RootPath, fsDesc->m_Path, 0x108);
                child->m_PathPrefix = 0;
                return GR_OK;
            }

            const DWORD attributes = GetFileAttributesA(fsDesc->m_Path);
            if (attributes != INVALID_FILE_ATTRIBUTES)
            {
                if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
                {
                    child->m_AccessFlags = fsDesc->m_Access;
                    child->AdoptDirectoryRoot(fsDesc->m_Path);
                    return GR_OK;
                }
                if (child->OpenWin32File(fsDesc->m_Path, fsDesc))
                {
                    std::strncpy(child->m_RootPath, fsDesc->m_Path, 0x108);
                    child->m_PathPrefix = 0;
                    child->m_AccessFlags = fsDesc->m_Access;
                    child->m_FileInstance = 1;
                    return GR_OK;
                }
            }

            // GetLastError is reported on THIS, not the child.
            if (child != nullptr)
                delete child;
            *created = nullptr;
            m_LastError = GetLastError();
            return (Genresult)(0xFFFFFFFA);
        }

        Genresult CreateRelative(Aggdesc* desc, void** created)
        {
            FileSystemDesc* fsDesc = reinterpret_cast<FileSystemDesc*>(desc);
            char resolved[0x105];
            if (JoinRoot(m_RootPath, fsDesc->m_Path, resolved, 0x104) == 0)
                return GR_GENERIC;

            const DWORD attributes = GetFileAttributesA(resolved);
            if (attributes == INVALID_FILE_ATTRIBUTES)
                return GR_GENERIC;

            if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
            {
                CDosFileSystem* child = new (std::nothrow) CDosFileSystem();
                if (child == nullptr)
                    return GR_GENERIC;
                child->AdoptDirectoryRoot(resolved);
                *created = static_cast<IFileSystem*>(child);
                return GR_OK;
            }

            // DAT_06b7a1d8; retail's 4-byte compare equals a case-sensitive strcmp.
            if (fsDesc->m_Implementation != nullptr && std::strcmp(fsDesc->m_Implementation, "DOS") == 0)
            {
                CDosFileSystem* child = new (std::nothrow) CDosFileSystem();
                // Retail (06B74758) uses the new object untested; the port fails like the
                // directory branch above.
                if (child == nullptr)
                    return GR_GENERIC;
                if (!child->OpenWin32File(resolved, fsDesc))
                {
                    delete child;
                    m_LastError = GetLastError();
                    return (Genresult)(0xFFFFFFFA);
                }
                // The root keeps Desc->Path as given, not the resolved path.
                std::strncpy(child->m_RootPath, fsDesc->m_Path, 0x108);
                child->m_PathPrefix = 0;
                child->m_AccessFlags = fsDesc->m_Access;
                child->m_FileInstance = 1;
                *created = static_cast<IFileSystem*>(child);
                return GR_OK;
            }

            // Not a "DOS" file: DACOM picks another "FileSystem" factory with desc+0x28 = this;
            // the field is cleared again afterwards.
            fsDesc->m_Parent = static_cast<IFileSystem*>(this);
            const Genresult result = g_Dacom->CreateInstance(desc, created);
            fsDesc->m_Parent = nullptr;
            return result;
        }
    public:
        // OpenNode (+0x60) is CFileSystemBase::OpenNode = LAB_06b756b0.

        int DACOM_API FindFirst(const char* pattern, WIN32_FIND_DATAA* findData) override
        {
            if (m_FileInstance != 0)
            {
                m_LastError = ERROR_FILE_NOT_FOUND;
                return -1;
            }
            char resolved[0x105] = {};
            // Retail (06B753AD) inverts the join test, so a pattern that joins fails with 0xA1,
            // and tests FindFirstFileA against 0; the port searches when the join succeeds and
            // treats INVALID_HANDLE_VALUE as the failure it is.
            if (JoinRoot(m_RootPath, pattern, resolved, 0x104) == 0)
            {
                m_LastError = ERROR_BAD_PATHNAME;
                return -1;
            }
            const HANDLE found =
                FindFirstFileA(resolved, findData);
            if (found == INVALID_HANDLE_VALUE)
            {
                CopyNestedLastError();
                return -1;
            }
            return (int)((unsigned long)(found));
        }
        int DACOM_API FindNext(unsigned long handle, WIN32_FIND_DATAA* findData) override
        {
            const BOOL result = FindNextFileA((HANDLE)(handle),
                                              findData);
            if (result == 0)
                CopyNestedLastError();
            return result;
        }
        int DACOM_API FindClose(unsigned long handle) override
        {
            const BOOL result = ::FindClose((HANDLE)(handle));
            if (result == 0)
                CopyNestedLastError();
            return result;
        }
    };

    class CUTFFileSystem final : public CFileSystemBase
    {
    public:
        CUTFFileSystem()
            : m_OwnPathPrefix(0), m_OpenNodeHandle(nullptr), m_ArchiveOwner(nullptr),
              m_ParentFileSystem(nullptr), m_Walker(nullptr), m_OwnRootHandle(nullptr)
        {
            std::memset(m_OwnPath, 0, sizeof(m_OwnPath));
            std::memset(m_CurrentPath, 0, sizeof(m_CurrentPath));
            m_OwnPath[0] = '\\';
            m_CurrentPath[0] = '\\';
        }

        ~CUTFFileSystem() override
        {
            if (m_OpenNodeHandle != nullptr)
            {
                ActiveWalker()->CloseHandle(m_OpenNodeHandle);
                m_OpenNodeHandle = nullptr;
            }
            if (m_ParentFileSystem != nullptr)
            {
                m_ParentFileSystem->Release();
                m_ParentFileSystem = nullptr;
            }
            if (m_ArchiveOwner != nullptr)
            {
                m_ArchiveOwner->Release();
                m_ArchiveOwner = nullptr;
            }
            if (m_Walker != nullptr)
            {
                delete m_Walker;
                m_Walker = nullptr;
            }
            if (m_MappingHandle != nullptr)
            {
                if (m_MappedView != nullptr)
                {
                    UnmapViewOfFile(m_MappedView);
                    m_MappedView = nullptr;
                    m_MappedSize = 0;
                }
                CloseHandle(m_MappingHandle);
                m_MappingHandle = nullptr;
            }
            else
            {
                m_MappedView = nullptr;
                m_MappedSize = 0;
            }
            if (m_FileHandle != INVALID_HANDLE_VALUE)
            {
                CloseHandle(m_FileHandle);
                m_FileHandle = INVALID_HANDLE_VALUE;
            }
            m_MapTokens.clear();
        }

        // The walker every walker-backed slot uses: +0x230's +0x238, else the own +0x238.
        UTFWalker* ActiveWalker() const
        {
            if (m_ArchiveOwner != nullptr)
                return m_ArchiveOwner->m_Walker;
            return m_Walker;
        }

        // This object's root handle: the own walker's slot 0, else +0x23c (a clone's node).
        UTFHandle* RootHandle() const
        {
            if (m_Walker != nullptr)
                return m_Walker->GetRootHandle();
            return m_OwnRootHandle;
        }

        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override
        {
            *instance = nullptr;
            FileSystemDesc* fsDesc = reinterpret_cast<FileSystemDesc*>(desc);
            if (fsDesc == nullptr || fsDesc->m_ComponentName == nullptr)
                return GR_GENERIC;
            if (fsDesc->m_Size != offsetof(FileSystemDesc, m_MemBuffer) && fsDesc->m_Size != offsetof(FileSystemDesc, m_FindHandle))
                return GR_INTERFACE_UNSUPPORTED;
            if (std::strcmp(fsDesc->m_ComponentName, "FileSystem") != 0)
                return GR_INTERFACE_UNSUPPORTED;
            if (fsDesc->m_Implementation != nullptr && std::strcmp(fsDesc->m_Implementation, "UTF") != 0)
                return GR_GENERIC;
            if (fsDesc->m_Access != READFILE_GENERIC_READ || fsDesc->m_Creation != READFILE_OPEN_EXISTING)
                return GR_GENERIC;

            // One exit stores *Out = Created and Releases the IDataBuffer the parent may have
            // handed out.
            Genresult result = GR_OK;
            void* created = nullptr;
            IDataBuffer* dataBuffer = nullptr;
            const char* openPath = fsDesc->m_Path;
            // The root test is on the own path +0x20 == "\" (the registered factory; an
            // archive or a clone holds the Desc->Path it was made from).
            const bool atRoot = m_OwnPath[0] == '\\' && m_OwnPath[1] == '\0';
            // Named UB: _fullpath's result is not checked; on failure retail hands
            // uninitialised stack bytes to _access/CreateFileA. Zero-filled here.
            char fullPath[0x104] = {};

            if (fsDesc->m_Parent != nullptr)
            {
                IFileSystem* parentFs = static_cast<IFileSystem*>(fsDesc->m_Parent);
                bool buildPath = true;
                if (atRoot &&
                    parentFs->QueryInterface(Iids::g_DataBuffer,
                                             reinterpret_cast<void**>(&dataBuffer)) == GR_OK)
                    buildPath = false;
                if (buildPath)
                {
                    char dirPath[0x104] = {};
                    char madePath[0x104] = {};
                    parentFs->GetFileSysPath(dirPath, 0x104);
                    _makepath(madePath, nullptr, dirPath, fsDesc->m_Path, nullptr);
                    _fullpath(fullPath, madePath, 0x104);
                    if (_access(fullPath, 0) == -1)
                        result = GR_GENERIC;
                    else
                        openPath = fullPath;
                }
            }

            if (result == GR_OK)
            {
                if (atRoot)
                    result = OpenArchiveFromDesc(fsDesc, openPath, dataBuffer, &created);
                else
                    result = CloneAtNode(fsDesc, &created);
            }

            *instance = created;
            if (dataBuffer != nullptr)
                dataBuffer->Release();
            return result;
        }

    private:
        void SetOwnPath(const char* path, UTFHandle* handle)
        {
            size_t length = std::strlen(path);
            if (length > sizeof(m_OwnPath) - 2)
                length = sizeof(m_OwnPath) - 2;
            m_OwnPathPrefix = (unsigned long)(length);
            std::memcpy(m_OwnPath, path, length);
            m_OwnPath[length] = '\0';
            if (handle == nullptr)
                return;
            m_OwnRootHandle = handle;
            if (!handle->IsDirectory())
                return;
            if ((long)(m_OwnPathPrefix) > 0 &&
                IsJoinSeparator(m_OwnPath[m_OwnPathPrefix - 1]))
                m_OwnPathPrefix = m_OwnPathPrefix - 1;
            m_OwnPath[m_OwnPathPrefix] = '\\';
        }

        static Genresult OpenArchiveFromDesc(FileSystemDesc* desc, const char* openPath,
                                             IDataBuffer* dataBuffer, void** created)
        {
            Genresult result = GR_OK;
            UTFArchiveMap map;
            map.file = INVALID_HANDLE_VALUE;
            map.mapping = nullptr;
            map.view = nullptr;
            map.size = 0;
            map.pos = 0;
            if (dataBuffer != nullptr)
            {
                result = GR_GENERIC;
                void* buffer = nullptr;
                unsigned long size = 0;
                if (dataBuffer->GetBuffer(&buffer, &size) == GR_OK && buffer != nullptr &&
                    size != 0)
                {
                    map.size = size;
                    map.view = buffer;
                    map.pos = 0;
                    result = OpenArchive(desc, &map, created);
                }
            }
            else
            {
                map.file = CreateFileA(openPath, desc->m_Access, desc->m_ShareMode,
                                       (LPSECURITY_ATTRIBUTES)(desc->m_Security),
                                       desc->m_Creation, desc->m_Flags,
                                       (HANDLE)(desc->m_TemplateFile));
                if (map.file == INVALID_HANDLE_VALUE && map.view == nullptr)
                    result = GR_GENERIC;
                else
                {
                    if (map.file != nullptr)
                    {
                        map.mapping =
                            CreateFileMappingA(map.file, nullptr, PAGE_READONLY, 0, 0, nullptr);
                        if (map.mapping != nullptr)
                        {
                            map.size = GetFileSize(map.file, nullptr);
                            map.view = MapViewOfFile(map.mapping, FILE_MAP_READ, 0, 0, map.size);
                            map.pos = 0;
                        }
                    }
                    result = OpenArchive(desc, &map, created);
                }
            }
            ReleaseArchiveMapping(&map);
            if (map.file != INVALID_HANDLE_VALUE)
            {
                CloseHandle(map.file);
                map.file = INVALID_HANDLE_VALUE;
            }
            ReleaseArchiveMapping(&map);
            return result;
        }

        static Genresult OpenArchive(FileSystemDesc* desc, UTFArchiveMap* map, void** out)
        {
            UTFHeader header;
            unsigned long got = 0;
            if (map->view != nullptr)
            {
                if (map->pos < map->size)
                {
                    got = map->size - map->pos;
                    if (got > UTF_HEADER_SIZE)
                        got = UTF_HEADER_SIZE;
                    std::memcpy(&header, static_cast<const char*>(map->view) + map->pos, got);
                    map->pos = map->pos + got;
                }
            }
            else
            {
                DWORD read = 0;
                if (ReadFile(map->file, &header, UTF_HEADER_SIZE, &read, nullptr) == 0)
                    return (Genresult)(0xFFFFFFFA);
                got = read;
            }
            if (got != UTF_HEADER_SIZE || header.magic != UTF_MAGIC || header.version != UTF_VERSION)
                return (Genresult)(0xFFFFFFFA);

            CUTFFileSystem* object = new CUTFFileSystem();
            if (header.nodeSize != UTF_NODE12 && header.nodeSize != UTF_NODE2C)
            {
                object->Release();
                *out = nullptr;
                return (Genresult)(0xFFFFFFFA);
            }
            object->m_Walker = new UTFWalker(header.nodeSize == UTF_NODE2C);

            object->m_FileHandle = map->file;
            map->file = INVALID_HANDLE_VALUE;
            object->m_MappingHandle = map->mapping;
            object->m_MappedView = map->view;
            object->m_MappedSize = map->size;
            object->m_MappedPos = map->pos;
            map->mapping = nullptr;
            map->view = nullptr;
            object->SetOwnPath(desc->m_Path, nullptr);
            object->m_AccessFlags = desc->m_Access;
            if (!object->m_Walker->InitializeArchiveView(object->m_FileHandle, object->m_MappedView, object->m_MappedSize))
            {
                object->Release();
                *out = nullptr;
                return (Genresult)(0xFFFFFFFA);
            }
            *out = static_cast<IFileSystem*>(object);
            return GR_OK;
        }

        Genresult CloneAtNode(FileSystemDesc* desc, void** created)
        {
            UTFWalker* activeW = ActiveWalker();
            if (activeW == nullptr)
                return GR_GENERIC;
            char dest[0x105] = {};
            ResolvePath(dest, desc->m_Path,
                   0x104);
            const unsigned long extra = desc->m_Size == offsetof(FileSystemDesc, m_MemBuffer) ? desc->m_FindHandle : 0xFFFFFFFF;
            UTFHandle* found =
                activeW->Open(dest, (unsigned long)(RootHandle()), extra);
            if (found == nullptr)
                return GR_GENERIC;

            CUTFFileSystem* child = new CUTFFileSystem();
            *created = static_cast<IFileSystem*>(child);
            child->SetOwnPath(desc->m_Path, found);
            if (child->m_ParentFileSystem != this)
            {
                child->m_ParentFileSystem = this;
                AddRef();
            }
            CUTFFileSystem* topmost = this;
            while (topmost->m_ParentFileSystem != nullptr)
                topmost = topmost->m_ParentFileSystem;
            if (child->m_ArchiveOwner != topmost)
            {
                child->m_ArchiveOwner = topmost;
                topmost->AddRef();
            }
            child->m_AccessFlags = m_AccessFlags & desc->m_Access;
            return GR_OK;
        }

    public:
        int DACOM_API GetCurrentPath(unsigned long maxChars, char* out) override
        {
            if (m_ParentFileSystem == nullptr)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return 0;
            }
            m_LastError = 0;
            return CopyClampedPathSuffix(out, maxChars, m_OwnPath + m_OwnPathPrefix);
        }

        // UTF LAB_06b73c70: signed clamp. No terminator fix-up when MaxChars cuts the path.
        void DACOM_API GetFileSysPath(char* out, unsigned long maxChars) override
        {
            long count = (long)(std::strlen(m_OwnPath)) + 1;
            if ((long)(maxChars) < count)
                count = (long)(maxChars);
            if (count > 0 && out != nullptr)
                std::memcpy(out, m_OwnPath, (size_t)(count));
        }

        // UTF LAB_06b73130: FUN_06b75420's body with the root = the current path +0x128.
        int DACOM_API ResolvePath(char* dest, const char* src, unsigned long destChars) override
        {
            return JoinRoot(m_CurrentPath, src,
                            dest, (long)(destChars));
        }

        int DACOM_API OpenNode(const char* name) override
        {
            UTFHandle* root = RootHandle();
            UTFWalker* activeW = ActiveWalker();
            if (root == nullptr || !root->IsDirectory() || activeW == nullptr)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return 0;
            }

            char dest[0x105];
            if (ResolvePath(dest, name,
                       0x104) == 0)
            {
                m_LastError = ERROR_BAD_PATHNAME;
                return 0;
            }

            UTFHandle* opened =
                activeW->Open(dest, (unsigned long)(RootHandle()), 0xFFFFFFFF);
            if (opened == nullptr)
            {
                m_LastError = ERROR_BAD_PATHNAME;
                return 0;
            }

            if (m_OpenNodeHandle != nullptr)
                activeW->CloseHandle(m_OpenNodeHandle);
            m_OpenNodeHandle = opened;
            // m_CurrentPath is +0x128; Len >= 1 after a successful join.
            const size_t len = std::strlen(dest);
            std::memcpy(m_CurrentPath, dest, len + 1);
            if (!IsJoinSeparator(m_CurrentPath[len - 1]))
            {
                m_CurrentPath[len] = '\\';
                m_CurrentPath[len + 1] = '\0';
            }
            return 1;
        }

        UTFHandle* ResolveHandle(unsigned long handle) const
        {
            if (handle == 0)
                return RootHandle();
            return UTFWalker::HandleFromValue(handle);
        }

        // UTF LAB_06b72e90: no handle -> m_LastError=5, -1; else the handle's size (slot 2).
        unsigned long DACOM_API GetSize(unsigned long handle, unsigned long* /*HighOut*/) override
        {
            UTFHandle* utfHandle = ResolveHandle(handle);
            if (utfHandle == nullptr)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return 0xFFFFFFFF;
            }
            return utfHandle->Size();
        }
        int DACOM_API SeekFile(unsigned long handle, unsigned long offLow, unsigned long*,
                             unsigned long origin) override
        {
            UTFHandle* utfHandle = ResolveHandle(handle);
            if (utfHandle == nullptr)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return -1;
            }
            const unsigned long size = utfHandle->Size();
            unsigned long newPos = offLow;
            if (origin == FILE_CURRENT)
                newPos = utfHandle->m_Position + offLow;
            else if (origin == FILE_END)
                newPos = size - offLow;
            if (newPos > size)
                return -1;
            utfHandle->m_Position = newPos;
            return (int)(newPos);
        }
        int DACOM_API GetFileTimes(unsigned long handle, FILETIME* creationOut, FILETIME* accessOut,
                             FILETIME* writeOut) override
        {
            UTFWalker* activeW = ActiveWalker();
            if (activeW == nullptr)
            {
                m_LastError = ERROR_INVALID_HANDLE;
                return 0;
            }
            UTFHandle* utfHandle = ResolveHandle(handle);
            if (utfHandle == nullptr)
            {
                m_LastError = ERROR_INVALID_HANDLE;
                return 0;
            }
            activeW->GetFileTimes((unsigned long)(utfHandle),
                                  creationOut,
                                  accessOut,
                                  writeOut);
            return 1;
        }
        int DACOM_API GetPathAttributes(const char* path) override
        {
            UTFWalker* activeW = ActiveWalker();
            if (activeW == nullptr)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return 0;
            }
            char dest[0x105];
            if (ResolvePath(dest, path, 0x104) == 0)
            {
                m_LastError = ERROR_BAD_PATHNAME;
                return 0;
            }
            const int attributes =
                activeW->GetAttributes(dest, (unsigned long)(RootHandle()));
            if (attributes == -1)
            {
                m_LastError = ERROR_BAD_PATHNAME;
                return 0;
            }
            return attributes;
        }
        int DACOM_API GetFilePosition(unsigned long handle, unsigned long* highOut) override
        {
            if (m_ParentFileSystem == nullptr || handle == 0)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return 0;
            }
            const int result = m_ParentFileSystem->GetFilePosition(handle, highOut);
            if (result == -1)
                m_LastError = (unsigned long)(m_ParentFileSystem->GetFileSystemError());
            return result;
        }

        int DACOM_API CloseFile(unsigned long handle) override
        {
            if (handle == 0xFFFFFFFF)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return 0;
            }
            UTFWalker* activeW = ActiveWalker();
            if (activeW == nullptr)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return 0;
            }
            std::list<UTFHandle*>::iterator token = FindMapToken(handle);
            if (token != m_MapTokens.end())
            {
                m_MapTokens.erase(token);
                return 1;
            }
            UTFHandle* utfHandle = nullptr;
            if (activeW->IsValidHandle(handle))
                utfHandle = UTFWalker::HandleFromValue(handle);
            if (utfHandle == nullptr)
            {
                // FUN_06b737a0 formats into a 0x2000 stack buffer with the owner's (+0x230) or
                // own +0x20 path.
                char message[0x2000];
                const char* path = m_ArchiveOwner != nullptr ? m_ArchiveOwner->m_OwnPath : m_OwnPath;
                _snprintf(message, sizeof(message), "attempting to close invalid handle (%s)", path);
                g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                      "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\DOSFile\\ReadFile\\BaseUTF.cpp",
                      0x29B, message);
                m_LastError = ERROR_INVALID_HANDLE;
                return 0;
            }
            return activeW->CloseHandle(utfHandle) ? 1 : 0;
        }

        int DACOM_API Read(unsigned long handle, void* buffer, unsigned long size,
                           unsigned long* bytesRead, unsigned long /*Extra*/) override
        {
            if (buffer == nullptr || size == 0)
            {
                m_LastError = 0x57;
                return 0;
            }
            UTFHandle* utfHandle = ResolveHandle(handle);
            if (utfHandle == nullptr)
            {
                m_LastError = ERROR_INVALID_HANDLE;
                return 0;
            }
            CUTFFileSystem* archive = m_ArchiveOwner;
            if (archive == nullptr)
            {
                archive = this;
                AddRef();
                Release();
            }
            if ((archive->m_FileHandle == INVALID_HANDLE_VALUE && archive->m_MappedView == nullptr) ||
                archive->m_Walker == nullptr)
            {
                m_LastError = 0x1E;
                return 0;
            }
            const unsigned long dataSection = ReadUTFDword(archive->m_Walker->GetView(), 0x24);
            const unsigned long position = utfHandle->m_Position;
            const unsigned long fileOff = dataSection + utfHandle->DataOffset() + position;
            unsigned long end = position + size;
            const unsigned long handleSize = utfHandle->Size();
            if (end > handleSize)
                end = handleSize;
            utfHandle->m_Position = end;
            unsigned long count = end - position;
            if (fileOff > archive->m_MappedSize)
            {
                m_LastError = 0x1E;
                return 0;
            }
            if (count > archive->m_MappedSize - fileOff)
                count = archive->m_MappedSize - fileOff;
            std::memcpy(buffer, static_cast<const char*>(archive->m_MappedView) + fileOff, count);
            archive->m_MappedPos = fileOff + count;
            if (count == 0)
            {
                m_LastError = 0x1E;
                return 0;
            }
            *bytesRead = count;
            return 1;
        }
        int DACOM_API CreateMapping(unsigned long fileKey, unsigned long, unsigned long protect,
                             unsigned long, unsigned long, unsigned long) override
        {
            if (protect != PAGE_READONLY || m_ArchiveOwner == nullptr || m_ArchiveOwner->m_MappedView == nullptr ||
                m_ArchiveOwner->m_Walker == nullptr)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return -1;
            }
            UTFHandle* utfHandle = nullptr;
            if (fileKey == 0)
                utfHandle = m_OwnRootHandle;
            else
                utfHandle = UTFWalker::HandleFromValue(fileKey);
            if (utfHandle == nullptr)
            {
                m_LastError = ERROR_INVALID_HANDLE;
                return -1;
            }
            m_MapTokens.push_back(utfHandle);
            return (int)((unsigned long)(&m_MapTokens.back()));
        }
        int DACOM_API MapFileView(unsigned long token, unsigned long access, unsigned long,
                             unsigned long offLow, unsigned long byteCount) override
        {
            if (access != FILE_MAP_READ)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return 0;
            }
            std::list<UTFHandle*>::iterator found = FindMapToken(token);
            if (found == m_MapTokens.end())
            {
                m_LastError = ERROR_INVALID_HANDLE;
                return -1;
            }
            UTFWalker* activeW = ActiveWalker();
            if (activeW == nullptr)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return 0;
            }
            UTFHandle* utfHandle = *found;
            if (utfHandle == nullptr)
            {
                m_LastError = ERROR_INVALID_HANDLE;
                return 0;
            }
            if (m_ArchiveOwner == nullptr || m_ArchiveOwner->m_MappedView == nullptr)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return 0;
            }
            if (byteCount > utfHandle->Size() - offLow)
            {
                m_LastError = ERROR_ACCESS_DENIED;
                return 0;
            }
            const unsigned long dataSection = ReadUTFDword(activeW->GetView(), 0x24);
            const unsigned long fileOff = dataSection + utfHandle->DataOffset();
            return (int)(
                (unsigned long)(static_cast<const char*>(m_ArchiveOwner->m_MappedView)) +
                fileOff + offLow);
        }

        // The +0x240 token whose payload address is Value.
        std::list<UTFHandle*>::iterator FindMapToken(unsigned long value)
        {
            std::list<UTFHandle*>::iterator it = m_MapTokens.begin();
            while (it != m_MapTokens.end())
            {
                if ((unsigned long)(&*it) == value)
                    return it;
                ++it;
            }
            return m_MapTokens.end();
        }

        // UTF LAB_06b739e0: 1 if parent UTF at +0x230, else error 5 / 0.
        int DACOM_API UnmapFileView(unsigned long) override
        {
            if (m_ArchiveOwner != nullptr)
                return 1;
            m_LastError = ERROR_ACCESS_DENIED;
            return 0;
        }

        int DACOM_API OpenByDesc(FileSystemDesc* desc) override
        {
            UTFWalker* activeW = ActiveWalker();
            if (activeW == nullptr)
            {
                m_LastError = ERROR_FILE_NOT_FOUND;
                return -1;
            }
            UTFHandle* opened = nullptr;
            if (m_OpenNodeHandle != nullptr)
            {
                const unsigned long extra = desc->m_Size == offsetof(FileSystemDesc, m_MemBuffer) ? desc->m_FindHandle : 0xFFFFFFFF;
                opened = activeW->Open(desc->m_Path, (unsigned long)(m_OpenNodeHandle),
                                       extra);
            }
            else
            {
                char dest[0x105];
                if (ResolvePath(dest,
                           desc->m_Path, 0x104) == 0)
                {
                    m_LastError = ERROR_BAD_PATHNAME;
                    return -1;
                }
                const unsigned long extra = desc->m_Size == offsetof(FileSystemDesc, m_MemBuffer) ? desc->m_FindHandle : 0xFFFFFFFF;
                opened = activeW->Open(dest, (unsigned long)(RootHandle()), extra);
            }
            if (opened == nullptr)
            {
                m_LastError = ERROR_FILE_NOT_FOUND;
                return -1;
            }
            return (int)((unsigned long)(opened));
        }

        // UTF LAB_06b73cc0: *Out = +0x234 (no Out check), AddRef it when set, return 0.
        int DACOM_API GetParentFileSystem(IFileSystem** out) override
        {
            *out = m_ParentFileSystem;
            if (m_ParentFileSystem != nullptr)
                m_ParentFileSystem->AddRef();
            return 0;
        }
        int DACOM_API InvokeLockedCallback(unsigned long arg0, unsigned long callback, unsigned long arg1) override
        {
            return m_ParentFileSystem->InvokeLockedCallback(arg0, callback, arg1);
        }
        int DACOM_API SetEndOfFile(unsigned long) override
        {
            m_LastError = ERROR_ACCESS_DENIED;
            return 0;
        }
        int DACOM_API FindFirst(const char* pattern, WIN32_FIND_DATAA* findData) override
        {
            UTFWalker* activeW = ActiveWalker();
            if (activeW == nullptr)
            {
                m_LastError = ERROR_FILE_NOT_FOUND;
                return -1;
            }
            WIN32_FIND_DATAA* out = findData;
            int result = -1;
            if (m_OpenNodeHandle != nullptr)
                result = activeW->FindFirst(pattern, out,
                                            (unsigned long)(m_OpenNodeHandle));
            else
            {
                char dest[0x105];
                if (ResolvePath(dest, pattern, 0x104) == 0)
                {
                    m_LastError = ERROR_BAD_PATHNAME;
                    return -1;
                }
                result = activeW->FindFirst(dest, out, (unsigned long)(m_OwnRootHandle));
            }
            if (result == -1)
                m_LastError = activeW->GetLastError();
            return result;
        }
        int DACOM_API FindNext(unsigned long handle, WIN32_FIND_DATAA* findData) override
        {
            UTFWalker* activeW = ActiveWalker();
            if (activeW == nullptr)
            {
                m_LastError = ERROR_FILE_NOT_FOUND;
                return 0;
            }
            const int result =
                activeW->FindNext(handle, findData);
            if (result == 0)
                m_LastError = activeW->GetLastError();
            return result;
        }
        int DACOM_API FindClose(unsigned long handle) override
        {
            UTFWalker* activeW = ActiveWalker();
            if (activeW == nullptr)
            {
                m_LastError = ERROR_FILE_NOT_FOUND;
                return 0;
            }
            const int result = activeW->FindClose(handle);
            if (result == 0)
                m_LastError = activeW->GetLastError();
            return result;
        }

        // +0x20: the path this object was created from (Desc->Path, "\" for the factory),
        // +0x124: its length / the clone's prefix, +0x128: the current path OpenNode keeps.
        char m_OwnPath[264];
        unsigned long m_OwnPathPrefix;
        char m_CurrentPath[264];
        UTFHandle* m_OpenNodeHandle;       // +0x22c, the handle OpenNode last opened
        CUTFFileSystem* m_ArchiveOwner;     // +0x230, AddRef'd
        CUTFFileSystem* m_ParentFileSystem; // +0x234, AddRef'd
        UTFWalker* m_Walker;               // +0x238, archives only
        UTFHandle* m_OwnRootHandle;        // +0x23c, a clone's node handle (owner's walker)
        std::list<UTFHandle*> m_MapTokens; // +0x240, Slot3C tokens
    };

    // CMemFileSystem::m_MemFlags: who owns the view and how it may grow.
    enum MemFileState
    {
        MEM_FILE_OWNS_VIEW = 0x1,     // the view is released with the file (FUN_06b77250)
        MEM_FILE_FIXED_SIZE = 0x2,    // wrapped caller buffer: writes are cut at m_AllocSize, no growing
        MEM_FILE_VIRTUAL_ALLOC = 0x4, // the view came from VirtualAlloc (else malloc)
    };

    class CMemFileSystem final : public CFileSystemBase
    {
    public:
        class CMemDataBuffer final : public IDataBuffer
        {
        public:
            explicit CMemDataBuffer(CMemFileSystem* ownerIn) : m_Owner(ownerIn) {}

            Genresult DACOM_API QueryInterface(const char* iid, void** out) override
            {
                return m_Owner->QueryInterface(iid, out);
            }
            unsigned long DACOM_API AddRef() override { return m_Owner->AddRef(); }
            unsigned long DACOM_API Release() override { return m_Owner->Release(); }
            // LAB_06b772a0 (slot 3 of the inner vtable 06b792e0, this = MEM+4): buffer [MEM+8],
            // size [MEM+0xC]. No argument checks.
            Genresult DACOM_API GetBuffer(void** outPtr, unsigned long* outSize) override
            {
                *outPtr = m_Owner->m_MappedView;
                *outSize = m_Owner->m_AllocSize;
                return GR_OK;
            }

            CMemFileSystem* m_Owner;
        };

        CMemFileSystem()
            : CFileSystemBase(), m_Inner(this), m_AllocSize(0), m_MemFlags(0), m_Access(0), m_LogicalSize(0)
        {
        }

        ~CMemFileSystem() override
        {
            ReleaseMemBuffer();
            m_MappedView = nullptr;
            m_MappingHandle = nullptr;
            m_FileHandle = INVALID_HANDLE_VALUE;
        }

        // LAB_06b77a50, table 06b79398: {"1.11_IFileSystem", 0}, {"1.11_IDataBuffer", 4}, null.
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            if (std::strcmp(Iids::g_FileSystem, iid) == 0)
            {
                IFileSystem* face = this;
                face->AddRef();
                *out = face;
                return GR_OK;
            }
            if (std::strcmp(Iids::g_DataBuffer, iid) == 0)
            {
                IDataBuffer* face = &m_Inner;
                face->AddRef();
                *out = face;
                return GR_OK;
            }
            *out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }

        // LAB_06b77290: no null check of Instance.
        Genresult DACOM_API CreateInstance(Aggdesc*, void** instance) override
        {
            *instance = nullptr;
            return GR_GENERIC;
        }
        int DACOM_API GetAccessFlags() override
        {
            return (int)(m_Access);
        }
        Genresult InitializeFromDescriptor(FileSystemDesc* desc)
        {
            if (desc->m_Parent != nullptr)
                return (Genresult)(0xFFFFFFFE);
            // FUN_06b777f0; "MEM" is DAT_06b7a1f0, compared case-sensitively.
            if (desc->m_Implementation == nullptr || std::strcmp(desc->m_Implementation, "MEM") != 0)
                return GR_GENERIC;

            m_Access = desc->m_Access;
            void* source = desc->m_MemBuffer;
            if ((desc->m_MemFlags & MEM_DESC_USE_BUFFER) == 0)
            {
                if (source != nullptr)
                    m_AllocSize = desc->m_MemSize;
                if (m_AllocSize != 0)
                {
                    m_MappedView = VirtualAlloc(nullptr, m_AllocSize, MEM_COMMIT, PAGE_READWRITE);
                    if (m_MappedView == nullptr)
                        m_AllocSize = 0;
                }
                m_MemFlags = m_MemFlags | (MEM_FILE_OWNS_VIEW | MEM_FILE_VIRTUAL_ALLOC);
            }
            else
            {
                m_MappedView = source;
                if (source == nullptr)
                    m_AllocSize = 0;
                else
                    m_AllocSize = desc->m_MemSize;
                if ((desc->m_MemFlags & MEM_DESC_OWN_BUFFER) != 0)
                    m_MemFlags = m_MemFlags | MEM_FILE_OWNS_VIEW;
                m_MemFlags = m_MemFlags | MEM_FILE_FIXED_SIZE;
            }

            m_MappedSize = m_AllocSize;
            if (m_MappedView != nullptr)
            {
                if (desc->m_Creation > 2 && desc->m_Creation < 5)
                    m_LogicalSize = m_AllocSize;
                if (source != nullptr && source != m_MappedView && m_AllocSize != 0)
                    std::memcpy(m_MappedView, source, m_AllocSize);
            }
            if (desc->m_Path != nullptr)
                CopyPath(m_RootPath, 264, desc->m_Path);
            m_MappedPos = 0;
            return GR_OK;
        }

        // FUN_06b77250: owned (flags & 1) -> VirtualFree(MEM_RELEASE) when flags & 4, else
        // free(); the view (+8) is released without a null test and cleared in every path.
        void ReleaseMemBuffer()
        {
            if ((m_MemFlags & MEM_FILE_OWNS_VIEW) != 0)
            {
                if ((m_MemFlags & MEM_FILE_VIRTUAL_ALLOC) != 0)
                {
                    VirtualFree(m_MappedView, 0, MEM_RELEASE);
                    m_MappedView = nullptr;
                    return;
                }
                free(m_MappedView);
            }
            m_MappedView = nullptr;
        }

        // MEM (table 06b792f0) LAB_06b775b0: +0x10 / +0x44 / +0x50 / +0x58 / +0x60 /
        // +0x64 / +0x70, and LAB_06b775d0: +0x54 / +0x5C / +0x6C / +0x74, return 0 and leave
        // m_LastError alone (+0x50 comes from the base).
        int DACOM_API CloseFile(unsigned long) override { return 0; }
        int DACOM_API UnmapFileView(unsigned long) override { return 0; }
        int DACOM_API RemoveNode(unsigned long) override { return 0; }

        int DACOM_API OpenNode(const char*) override { return 0; }
        int DACOM_API RemoveFile(unsigned long) override { return 0; }
        int DACOM_API GetPathAttributes(const char*) override { return 0; }
        int DACOM_API CreateNode(const char*, unsigned long) override { return 0; }

        int DACOM_API GetCurrentPath(unsigned long, char*) override { return 0; }
        int DACOM_API MoveFileTo(unsigned long, unsigned long) override { return 0; }
        int DACOM_API SetPathAttributes(unsigned long, unsigned long) override { return 0; }
        int DACOM_API GetFileSystemError() override { return 0; }

        int DACOM_API OpenByDesc(FileSystemDesc*) override { return -1; }
        int DACOM_API InvokeLockedCallback(unsigned long arg0, unsigned long callback, unsigned long arg1) override
        {
            return InvokeDosRootLockedCall(arg0, callback, arg1);
        }
        int DACOM_API ResolvePath(char* destArg, const char* srcArg,
                             unsigned long destCharsArg) override
        {
            char* dest = destArg;
            const char* src = srcArg;
            const long destChars = (long)(destCharsArg);
            int result = 1;
            if (destChars <= 0)
                return 0;
            if (src[0] == '\\' || src[0] == '/')
            {
                std::strncpy(dest, src, (size_t)(destChars));
                dest[destChars - 1] = '\0';
                return 1;
            }
            std::strncpy(dest, m_RootPath, (size_t)(destChars));
            if (src[0] == '.')
            {
                if (IsJoinSeparator(src[1]))
                    src = src + 2;
                while (src[0] == '.' && src[1] == '.')
                {
                    const long length = (long)(std::strlen(dest));
                    if (length <= 2)
                        result = 0;
                    else
                    {
                        dest[length - 1] = '\0';
                        char* lastSeparator = nullptr;
                        for (char* cursor = dest; *cursor != '\0'; ++cursor)
                        {
                            if (IsJoinSeparator(*cursor))
                                lastSeparator = cursor;
                        }
                        if (lastSeparator != nullptr)
                            lastSeparator[1] = '\0';
                        else
                            result = 0;
                    }
                    src = src + 2;
                    if (IsJoinSeparator(src[0]))
                        src = src + 1;
                }
            }
            const long length = (long)(std::strlen(dest));
            const long remaining = destChars - length;
            if (remaining > 0)
                std::strncpy(dest + length, src, (size_t)(remaining));
            return result;
        }

        // MEM LAB_06b77690: *Out = 0 (no Out check), return -1.
        int DACOM_API GetParentFileSystem(IFileSystem** out) override
        {
            *out = nullptr;
            return -1;
        }
        int DACOM_API GetFilePosition(unsigned long handle, unsigned long* highOut) override
        {
            if (handle != 0)
                return -1;
            if (highOut != 0)
                *highOut = 0;
            return (int)(m_MappedPos);
        }

        // MEM vtable 06b792f0 +0x18 = LAB_06b77330, not the DOS failure stub.
        int DACOM_API Write(unsigned long handle, const void* buffer, unsigned long size,
                             unsigned long* bytesWritten, const void* positionOverride) override
        {
            if (handle != 0 || (m_Access & READFILE_GENERIC_WRITE) == 0)
                return 0;
            if (positionOverride != nullptr)
                std::memcpy(&m_MappedPos, static_cast<const char*>(positionOverride) + 8,
                            sizeof(m_MappedPos));
            unsigned long toWrite = size;
            const unsigned long end = m_MappedPos + size;
            if (end > m_AllocSize)
            {
                if ((m_MemFlags & MEM_FILE_FIXED_SIZE) != 0)
                {
                    if (m_MappedPos >= m_AllocSize)
                        toWrite = 0;
                    else
                        toWrite = m_AllocSize - m_MappedPos;
                }
                else
                {
                    // Retail's round-up (+0xFFFF, 4 KB mask): unsigned, wraps, no clamp.
                    const unsigned long newSize = (end + 0xFFFF) & 0xFFFFF000;
                    void* newView = VirtualAlloc(nullptr, newSize, MEM_COMMIT, PAGE_READWRITE);
                    if (newView == nullptr)
                        toWrite = 0;
                    else
                    {
                        if (m_MappedView != nullptr)
                        {
                            std::memcpy(newView, m_MappedView, m_AllocSize);
                            VirtualFree(m_MappedView, 0, MEM_RELEASE);
                        }
                        m_MappedView = newView;
                        m_AllocSize = newSize;
                        m_MappedSize = newSize;
                        m_MemFlags = m_MemFlags | MEM_FILE_VIRTUAL_ALLOC;
                    }
                }
            }
            if (toWrite != 0)
                std::memcpy(static_cast<char*>(m_MappedView) + m_MappedPos, buffer, toWrite);
            if (bytesWritten != nullptr)
                *bytesWritten = toWrite;
            m_MappedPos = m_MappedPos + toWrite;
            if (toWrite != 0 && m_LogicalSize < m_MappedPos)
                m_LogicalSize = m_MappedPos;
            return 1;
        }
        int DACOM_API SetEndOfFile(unsigned long) override
        {
            if ((m_Access & READFILE_GENERIC_WRITE) == 0)
                return 0;
            if (m_MappedPos > m_AllocSize)
            {
                if ((m_MemFlags & MEM_FILE_FIXED_SIZE) != 0)
                    return 0;
                const unsigned long newSize = (m_MappedPos + 0xFFFF) & 0xFFFFF000;
                void* newView = VirtualAlloc(nullptr, newSize, MEM_COMMIT, PAGE_READWRITE);
                if (newView != nullptr)
                {
                    if (m_MappedView != nullptr)
                    {
                        std::memcpy(newView, m_MappedView, m_AllocSize);
                        VirtualFree(m_MappedView, 0, MEM_RELEASE);
                    }
                    m_MappedView = newView;
                    m_MemFlags = m_MemFlags | MEM_FILE_VIRTUAL_ALLOC;
                    m_AllocSize = newSize;
                    m_MappedSize = newSize;
                }
            }
            m_LogicalSize = m_MappedPos;
            return 1;
        }
        int DACOM_API GetOverlappedResult(unsigned long, unsigned long, unsigned long, unsigned long) override
        {
            return 0;
        }
        int DACOM_API LockFileRegion(unsigned long, unsigned long, unsigned long, unsigned long,
                             unsigned long) override
        {
            return 1;
        }
        int DACOM_API UnlockFileRegion(unsigned long, unsigned long, unsigned long, unsigned long,
                             unsigned long) override
        {
            return 1;
        }
        int DACOM_API GetFileTimes(unsigned long, FILETIME*, FILETIME*, FILETIME*) override
        {
            return 0;
        }
        int DACOM_API SetFileTimes(unsigned long, unsigned long, unsigned long, unsigned long) override
        {
            return 0;
        }
        int DACOM_API CreateMapping(unsigned long, unsigned long, unsigned long, unsigned long,
                             unsigned long, unsigned long) override
        {
            return 0;
        }
        int DACOM_API MapFileView(unsigned long, unsigned long, unsigned long, unsigned long,
                             unsigned long) override
        {
            return 0;
        }
        int DACOM_API CopyFileTo(unsigned long, unsigned long, unsigned long) override
        {
            return 0;
        }

        int DACOM_API Read(unsigned long handle, void* buffer, unsigned long size,
                           unsigned long* bytesRead, unsigned long extra) override
        {
            if (handle != 0)
                return 0;
            if (extra != 0)
                m_MappedPos = reinterpret_cast<const OVERLAPPED*>(extra)->Offset;
            if (m_MappedPos > m_LogicalSize)
                m_MappedPos = m_LogicalSize;
            unsigned long remain = 0;
            if (m_MappedPos < m_LogicalSize)
                remain = m_LogicalSize - m_MappedPos;
            unsigned long got = size;
            if (got > remain)
                got = remain;
            // No checks on Buffer or BytesRead.
            std::memcpy(buffer, static_cast<char*>(m_MappedView) + m_MappedPos, got);
            *bytesRead = got;
            m_MappedPos = m_MappedPos + got;
            return 1;
        }

        unsigned long DACOM_API GetSize(unsigned long handle, unsigned long* highOut) override
        {
            if (handle != 0)
                return 0xFFFFFFFF;
            if (highOut != 0)
                *highOut = 0;
            return m_LogicalSize;
        }
        int DACOM_API SeekFile(unsigned long handle, unsigned long offLow, unsigned long* offHighOut,
                             unsigned long origin) override
        {
            // MEM LAB_06b77460: FILE_END is relative to the allocation size (+0xC), unsigned, no
            // clamp.
            if (handle != 0)
                return -1;
            unsigned long newPos = offLow;
            if (origin == FILE_CURRENT)
                newPos = m_MappedPos + offLow;
            else if (origin == FILE_END)
                newPos = m_AllocSize - offLow;
            m_MappedPos = newPos;
            if (offHighOut != 0)
                *offHighOut = 0;
            return (int)(newPos);
        }

        CMemDataBuffer m_Inner;
        unsigned long m_AllocSize;
        unsigned long m_MemFlags;
        unsigned long m_Access;
        unsigned long m_LogicalSize;
    };

    class CMemFactory final : public CNamedFactory
    {
    public:
        CMemFactory() : CNamedFactory("FileSystem") {}

        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override
        {
            if (desc->size != sizeof(FileSystemDesc) || std::strcmp(desc->interfaceName, m_Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            CMemFileSystem* object = new (std::nothrow) CMemFileSystem();
            if (object == nullptr)
            {
                *instance = nullptr;
                return GR_OUT_OF_MEMORY;
            }
            FileSystemDesc* memDesc = reinterpret_cast<FileSystemDesc*>(desc);
            const Genresult initResult = object->InitializeFromDescriptor(memDesc);
            if (initResult != GR_OK)
            {
                delete object;
                *instance = nullptr;
                return initResult;
            }
            *instance = static_cast<IFileSystem*>(object);
            return GR_OK;
        }
    };

    template <typename FFactoryType>
    bool OpenSearchPathEntry(FFactoryType* factory, char* path, IFileSystem** out)
    {
        unsigned char raw[0x34];
        std::memset(raw, 0, sizeof(raw));
        FileSystemDesc* desc = reinterpret_cast<FileSystemDesc*>(raw);
        desc->m_Size = offsetof(FileSystemDesc, m_MemBuffer);
        desc->m_ComponentName = "FileSystem";
        desc->m_Implementation = "DOS";
        desc->m_Path = path;
        desc->m_Access = READFILE_GENERIC_READ;
        desc->m_ShareMode = FILE_SHARE_READ;
        desc->m_Creation = READFILE_OPEN_EXISTING;
        desc->m_Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
        desc->m_FindHandle = 0xFFFFFFFF;

        bool result = false;
        IFileSystem* created = nullptr;
        *out = nullptr;
        char* rest = nullptr;
        const char first = path[0];
        if ((first == '\\' || first == '/') && (path[1] == '\\' || path[1] == '/'))
        {
            if (path[2] == '\\' || path[2] == '/')
                return false;
            char* cursor = path + 3;
            if (*cursor == '\0')
                return false;
            while (*cursor != '\\' && *cursor != '/')
            {
                cursor = cursor + 1;
                if (*cursor == '\0')
                    return false;
            }
            cursor = cursor + 1;
            if (*cursor == '\\' || *cursor == '/')
                return false;
            while (*cursor != '\0' && *cursor != '\\' && *cursor != '/')
                cursor = cursor + 1;
            if (*cursor != '\0')
            {
                *cursor = '\0';
                rest = cursor + 1;
            }
        }
        else
        {
            char* cursor = path + 1;
            if (std::isalpha((unsigned char)(first)) != 0 && path[1] == ':')
                cursor = path + 3;
            while (*cursor != '\0' && *cursor != '\\' && *cursor != '/')
                cursor = cursor + 1;
            if (*cursor != '\0')
            {
                *cursor = '\0';
                rest = cursor + 1;
            }
            // Retail releases Created here when set; it is always null at this point.
        }

        if (factory->CreateInstance(reinterpret_cast<Aggdesc*>(desc), reinterpret_cast<void**>(&created)) == GR_OK)
        {
            if (rest != nullptr && *rest != '\0')
                result = OpenSearchPathEntry(created, rest, out);
            else
            {
                *out = created;
                created->AddRef();
                result = true;
            }
        }
        if (created != nullptr)
            created->Release();
        return result;
    }

    // Ordered child file systems searched for an instance request.
    class CSearchPathInstance final : public ISearchPath
    {
    public:
        CSearchPathInstance() : m_RefCount(1), m_ChildCount(0)
        {
            std::memset(m_PathText, 0, sizeof(m_PathText));
        }

        // FUN_06b78210. The vector frees itself here.
        ~CSearchPathInstance()
        {
            ReleaseChildren();
            m_ChildCount = 0;
            m_PathText[0] = '\0';
        }

        // LAB_06b78140, table 06b793d8: {"1.11_ISearchPath", 0}, {"1.11_IComponentFactory", 0},
        // null. Both entries resolve to this.
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            if (std::strcmp(Iids::SearchPath, iid) != 0 && std::strcmp(Iids::g_ComponentFactory, iid) != 0)
            {
                *out = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            ISearchPath* face = this;
            face->AddRef();
            *out = face;
            return GR_OK;
        }

        unsigned long DACOM_API AddRef() override
        {
            m_RefCount = m_RefCount + 1;
            return m_RefCount;
        }

        unsigned long DACOM_API Release() override
        {
            if (m_RefCount != 0)
                m_RefCount = m_RefCount - 1;
            const unsigned long remaining = m_RefCount;
            if (remaining == 0)
            {
                m_RefCount = 1;
                delete this;
                return 0;
            }
            return remaining;
        }

        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override
        {
            *instance = nullptr;
            Genresult result = (Genresult)(0xFFFFFFFA);
            for (int index = 0; index < m_ChildCount; ++index)
            {
                IFileSystem* child = m_Children[(size_t)(index)];
                if (child == nullptr)
                    continue;
                result = child->CreateInstance(desc, instance);
                if (result == GR_OK)
                    return result;
            }
            return result;
        }

        int DACOM_API SetPath(const char* pathList) override
        {
            if (pathList == nullptr)
                return -2;
            ReleaseChildren();
            m_ChildCount = 0;
            m_PathText[0] = '\0';
            std::strncpy(m_PathText, pathList, 0x104);
            char local[0x108];
            std::memset(local, 0, sizeof(local));
            std::memcpy(local, m_PathText, 0x104);
            m_ChildCount = SplitSearchPath(local, 0);
            return 0;
        }

        int SplitSearchPath(char* str, int depth)
        {
            char* segment = str;
            char* semi = std::strchr(segment, ';');
            while (semi != nullptr)
            {
                *semi = '\0';
                if (semi != segment)
                {
                    const int count = SplitSearchPath(semi + 1, depth + 1);
                    OpenSearchPathSlot((size_t)(depth), segment);
                    return count;
                }
                segment = semi + 1;
                semi = std::strchr(segment, ';');
            }
            int count = depth;
            if (*segment != '\0')
                count = count + 1;
            if (count != 0)
                m_Children.assign((size_t)(count), nullptr);
            if (*segment != '\0')
                OpenSearchPathSlot((size_t)(count - 1), segment);
            return count;
        }

        void OpenSearchPathSlot(size_t slot, char* segment)
        {
            if (m_Children[slot] != nullptr)
            {
                m_Children[slot]->Release();
                m_Children[slot] = nullptr;
            }
            OpenSearchPathEntry(g_Dacom, segment, &m_Children[slot]);
        }

        // LAB_06b77fc0: copy the path at +4.
        int DACOM_API GetPath(char* dest, unsigned long maxChars) override
        {
            char* out = dest;
            unsigned long len = (unsigned long)(std::strlen(m_PathText)) + 1;
            unsigned long copyLen = maxChars;
            if (maxChars >= len)
                copyLen = len;
            if (copyLen == 0 || out == nullptr)
                return (int)(copyLen);
            std::memcpy(out, m_PathText, copyLen);
            out[copyLen - 1] = '\0';
            return (int)(copyLen);
        }

        // Inlined twice in retail: slots are released from the last to the first.
        void ReleaseChildren()
        {
            for (size_t index = m_Children.size(); index > 0; --index)
            {
                if (m_Children[index - 1] != nullptr)
                {
                    m_Children[index - 1]->Release();
                    m_Children[index - 1] = nullptr;
                }
            }
            m_Children.clear();
        }

        unsigned long m_RefCount;            // +0x114
        char m_PathText[0x108];              // +0x4
        std::vector<IFileSystem*> m_Children; // +0x10c block, slot count = size()
        int m_ChildCount;                    // +0x110
    };

    class CSearchPathFactory final : public CNamedFactory
    {
    public:
        CSearchPathFactory() : CNamedFactory("SearchPath") {}

        // LAB_06b78090: case-sensitive name compare; the object is calloc(0x118) in retail.
        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override
        {
            if (desc->size != sizeof(Aggdesc) || std::strcmp(desc->interfaceName, m_Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            CSearchPathInstance* object = new (std::nothrow) CSearchPathInstance();
            if (object == nullptr)
            {
                *instance = nullptr;
                return GR_OUT_OF_MEMORY;
            }
            *instance = static_cast<ISearchPath*>(object);
            return GR_OK;
        }
    };
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(instance);
        g_DosFactory = new (std::nothrow) CDosFileSystem();
        if (g_DosFactory == nullptr)
            return TRUE;
        g_DosRootLock = &g_DosFactory->m_Lock;
        g_Dacom = DACOM_Acquire();
        if (g_Dacom == nullptr)
            return TRUE;
        g_Dacom->RegisterComponent(g_DosFactory, "FileSystem", reinterpret_cast<void*>(0x40000000));
        g_DosFactory->Release();

        // FUN_06b73d60 / FUN_06b77900 / FUN_06b78020 return null on allocation failure; a
        // null UTF or MEM factory is skipped, a null SearchPath factory ends the attach.
        CUTFFileSystem* utfFactory = new (std::nothrow) CUTFFileSystem();
        if (utfFactory != nullptr)
        {
            g_Dacom->RegisterComponent(utfFactory, "FileSystem", reinterpret_cast<void*>(0x80000000));
            utfFactory->Release();
        }

        CMemFactory* memFactory = new (std::nothrow) CMemFactory();
        if (memFactory != nullptr)
        {
            g_Dacom->RegisterComponent(memFactory, "FileSystem", reinterpret_cast<void*>(0x80000000));
            memFactory->Release();
        }

        CSearchPathFactory* searchFactory = new (std::nothrow) CSearchPathFactory();
        if (searchFactory == nullptr)
            return TRUE;
        g_Dacom->RegisterComponent(searchFactory, "SearchPath", reinterpret_cast<void*>(0x80000000));
        searchFactory->Release();
    }
    else if (reason == DLL_PROCESS_DETACH)
    {
        // FUN_06b76220 param==0: FUN_06b73e00 is empty; Release DAT_06b7a220
        // (ICOManager). No UnregisterComponent; DAT_06b7a220 is not cleared.
        if (g_Dacom != nullptr)
            g_Dacom->Release();
    }
    return TRUE;
}
