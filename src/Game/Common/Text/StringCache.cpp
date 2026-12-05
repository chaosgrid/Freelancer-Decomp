// The string cache: the static string pool, its case-insensitive intern index and the static
// owner whose destructor drops that index.
//
// Also StringAlloc, StringShutdown and CacheString::clear, and the port's tally of the bytes each
// source (the game, a client) put into the pool, logged once when the pool is first found full
// (StringCacheSetSource). g_StringCacheOwner must be constructed (its atexit destructor
// registered) before the CacheString globals of the goods files (EquipDesc::CARGO_BAY_HP_NAME),
// so this file keeps INIReader.cpp's slot in Common.vcxproj, first among its siblings.
//
// Retail: Common.dll, Common\StringCache.cpp.

#include "Common/INIReader.h"
#include "Common/Archetype.h" // CacheString (clear lives with the StringCache pool)

#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"

#include <stdio.h>
#include <string.h>

#include <map>
#include <utility>

// Types and helpers local to this file.
namespace
{
    const char g_StringCacheSourcePath[] = "E:\\FL\\Scratch\\Source\\Common\\StringCache.cpp";

    // StringCache.cpp. One static pool of 0x180000 bytes (.data 0640a810..0658a80f; the overflow
    // message prints it as 0x600 KB). Byte 0 is the shared empty string: StringAlloc(null / "")
    // and CacheString::clear both hand it out. Interned strings grow up from the bottom cursor,
    // temporary ones down from the top cursor; nothing is ever freed or moved, so every pointer
    // stays valid until the process ends (StringShutdown only drops the index).
    const unsigned int STRING_CACHE_POOL_BYTES = 0x180000;
    char g_StringCachePool[STRING_CACHE_POOL_BYTES];                // DAT_0640a810
    unsigned int g_StringCacheBottom = 1;                         // DAT_063edb6c (.data = 1)
    unsigned int g_StringCacheTop = STRING_CACHE_POOL_BYTES;         // DAT_063edb70 (.data = 0x180000)
    unsigned int g_StringCacheInternedCount = 1;                  // DAT_063edb74 (.data = 1)
    unsigned int g_StringCacheTemporaryCount = 0;                 // DAT_0658a810

    // The intern index (DAT_0658a814): a unique map keyed by the pooled copy, ordered by DACOM
    // stricmp (06333ea0 find, 06333f30 insert, 06333af0 clear), so interning is
    // case-insensitive. The mapped value is the pooled pointer itself.
    struct StringCacheLess
    {
        bool operator()(char const* left, char const* right) const
        {
            return CallDacomStricmp(left, right) < 0;
        }
    };

    typedef std::map<char const*, char*, StringCacheLess> StringCacheIndex;
    StringCacheIndex* g_StringCacheIndex = nullptr;              // DAT_0658a814

    // FUN_06333bb0 (thiscall on the StringCache object at DAT_0640a800, which it never reads):
    // operator new of the index the first time an interned string is requested.
    void EnsureStringCacheIndex()
    {
        if (g_StringCacheIndex == nullptr)
            g_StringCacheIndex = new StringCacheIndex();
    }

    // Shared by StringShutdown and the atexit destructor LAB_06333ac0. The pool and its cursors
    // stay.
    void DestroyStringCacheIndex()
    {
        if (g_StringCacheIndex == nullptr)
            return;
        delete g_StringCacheIndex;
        g_StringCacheIndex = nullptr;
    }

    // The static StringCache object at DAT_0640a800. Its static initializer LAB_06333ab0 only
    // registers LAB_06333ac0 with atexit; this destructor is that registration.
    struct StringCacheOwner
    {
        ~StringCacheOwner()
        {
            DestroyStringCacheIndex();
        }
    };

    StringCacheOwner g_StringCacheOwner;

    // Port-only: which source put the strings into the pool, for one log line when the pool is
    // found full. Source 0 is everything not attributed to a client (the game's own data, the
    // whole of single player, the client process); 1..128 are the ids RemoteClient gives its
    // 128 connections. Per source: the strings copied into the pool (interned or temporary)
    // and the bytes they took. The source is per thread: the server dispatches client packets
    // on its own thread, and FLServer's window thread must not be counted against a client.
    const unsigned int STRING_CACHE_SOURCE_COUNT = 129;

    struct StringCacheTally
    {
        unsigned int strings;
        unsigned int bytes;
    };

    StringCacheTally g_StringCacheTally[STRING_CACHE_SOURCE_COUNT];
    thread_local unsigned int g_StringCacheSource = 0;
    bool g_StringCacheFullReported = false;

    void CountStringCacheCopy(unsigned int bytes)
    {
        StringCacheTally& tally = g_StringCacheTally[g_StringCacheSource];
        tally.strings += 1;
        tally.bytes += bytes;
    }

    // The first time a StringAlloc fails in a process: the bytes and strings of the game's own
    // data, of all clients, and of the (at most) three clients that took the most bytes.
    void ReportStringCacheFull(int line)
    {
        if (g_StringCacheFullReported)
            return;
        g_StringCacheFullReported = true;

        unsigned int clientStrings = 0;
        unsigned int clientBytes = 0;
        unsigned int top[3] = {0, 0, 0};
        for (unsigned int source = 1; source < STRING_CACHE_SOURCE_COUNT; ++source)
        {
            StringCacheTally const& tally = g_StringCacheTally[source];
            clientStrings += tally.strings;
            clientBytes += tally.bytes;
            if (tally.strings == 0)
                continue;
            unsigned int candidate = source;
            for (unsigned int rank = 0; rank < 3; ++rank)
            {
                if (top[rank] != 0 && g_StringCacheTally[candidate].bytes <= g_StringCacheTally[top[rank]].bytes)
                    continue;

                unsigned int const displaced = top[rank];
                top[rank] = candidate;
                candidate = displaced;
                if (candidate == 0)
                    break;
            }
        }

        // At most 62 + 2 x 52 characters: "; most from client 128: 4294967295 bytes in 4294967295
        // strings", then two ", client ..." parts.
        char clients[192];
        clients[0] = '\0';
        for (unsigned int rank = 0; rank < 3 && top[rank] != 0; ++rank)
        {
            sprintf(clients + strlen(clients), "%s client %u: %u bytes in %u strings",
                    rank == 0 ? "; most from" : ",", top[rank], g_StringCacheTally[top[rank]].bytes,
                    g_StringCacheTally[top[rank]].strings);
        }
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: StringCache full: game data %u bytes in %u strings, clients %u bytes "
              "in %u strings%s",
              g_StringCacheSourcePath, line, g_StringCacheTally[0].bytes, g_StringCacheTally[0].strings, clientBytes,
              clientStrings, clients);
    }
} // namespace

void __cdecl StringCacheSetSource(unsigned int clientID)
{
    // Port-only (the original has no such function): RemoteClient.dll names the client whose
    // packet the server thread is handling, and 0 again afterwards; an id outside 1..128 counts
    // as 0.
    g_StringCacheSource = clientID < STRING_CACHE_SOURCE_COUNT ? clientID : 0;
}

char* __cdecl StringAlloc(char const* text, bool temporary)
{
    // 06333ca0.
    if (text == nullptr || *text == '\0')
        return g_StringCachePool;

    if (temporary)
    {
        // Not interned: the copy goes directly below the top cursor.
        unsigned int const length = (unsigned int)strlen(text);
        if (length + 1 > g_StringCacheTop - g_StringCacheBottom)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: StringCache overflow! (%d KB)", g_StringCacheSourcePath,
                  0xb9, 0x600);
            ReportStringCacheFull(0xb9);
            return g_StringCachePool;
        }
        g_StringCacheTop -= length + 1;
        char* const copy = g_StringCachePool + g_StringCacheTop;
        memcpy(copy, text, length + 1);
        g_StringCacheTemporaryCount += 1;
        CountStringCacheCopy(length + 1);
        return copy;
    }

    EnsureStringCacheIndex();
    StringCacheIndex::iterator const found = g_StringCacheIndex->find(text);
    if (found != g_StringCacheIndex->end() && found->second != nullptr)
        return found->second;

    unsigned int const length = (unsigned int)strlen(text);
    if (length + 1 > g_StringCacheTop - g_StringCacheBottom)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: StringCache overflow! (%d KB)", g_StringCacheSourcePath,
              0xa9, 0x600);
        ReportStringCacheFull(0xa9);
        return g_StringCachePool;
    }

    // Unique insert of {copy, 0}: an existing key (with a null value) keeps its node.
    char* const copy = g_StringCachePool + g_StringCacheBottom;
    memcpy(copy, text, length + 1);
    std::pair<StringCacheIndex::iterator, bool> const inserted =
        g_StringCacheIndex->insert(StringCacheIndex::value_type(copy, nullptr));
    inserted.first->second = copy;
    g_StringCacheInternedCount += 1;
    g_StringCacheBottom = g_StringCacheBottom + length + 1;
    CountStringCacheCopy(length + 1);
    return copy;
}

void CacheString::Clear()
{
    // 06333e30: the pool's shared empty string.
    m_Value = g_StringCachePool;
}

void __cdecl StringShutdown()
{
    // 06333c70. The pool cursors are not reset, so later StringAlloc calls keep appending.
    DestroyStringCacheIndex();
}
