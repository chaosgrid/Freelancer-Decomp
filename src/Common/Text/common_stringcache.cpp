// The string cache: the static string pool, its case-insensitive intern index and the static
// owner whose destructor drops that index.
//
// Also StringAlloc, StringShutdown and CacheString::clear, and the port's tally of the bytes each
// source (the game, a client) put into the pool, logged once when the pool is first found full
// (StringCacheSetSource). GStringCacheOwner must be constructed (its atexit destructor
// registered) before the CacheString globals of the goods files (EquipDesc::CARGO_BAY_HP_NAME),
// so this file keeps common_ini.cpp's slot in Common.vcxproj, first among its siblings.
//
// Retail: Common.dll, Common\StringCache.cpp.

#include "common_ini.h"
#include "common_archetype.h" // CacheString (clear lives with the StringCache pool)

#include "dacom.h"
#include "Core/common_dacom_stricmp.h"

#include <stdio.h>
#include <string.h>

#include <map>
#include <utility>

namespace
{
    const char StringCacheSource[] = "E:\\FL\\Scratch\\Source\\Common\\StringCache.cpp";

    // StringCache.cpp. One static pool of 0x180000 bytes (.data 0640a810..0658a80f; the overflow
    // message prints it as 0x600 KB). Byte 0 is the shared empty string: StringAlloc(null / "")
    // and CacheString::clear both hand it out. Interned strings grow up from the bottom cursor,
    // temporary ones down from the top cursor; nothing is ever freed or moved, so every pointer
    // stays valid until the process ends (StringShutdown only drops the index).
    const unsigned int StringCachePoolBytes = 0x180000;
    char GStringCachePool[StringCachePoolBytes];                // DAT_0640a810
    unsigned int GStringCacheBottom = 1;                         // DAT_063edb6c (.data = 1)
    unsigned int GStringCacheTop = StringCachePoolBytes;         // DAT_063edb70 (.data = 0x180000)
    unsigned int GStringCacheInternedCount = 1;                  // DAT_063edb74 (.data = 1)
    unsigned int GStringCacheTemporaryCount = 0;                 // DAT_0658a810

    // The intern index (DAT_0658a814): a unique map keyed by the pooled copy, ordered by DACOM
    // stricmp (06333ea0 find, 06333f30 insert, 06333af0 clear), so interning is
    // case-insensitive. The mapped value is the pooled pointer itself.
    struct FStringCacheLess
    {
        bool operator()(char const* Left, char const* Right) const
        {
            return CallDacomStricmp(Left, Right) < 0;
        }
    };

    typedef std::map<char const*, char*, FStringCacheLess> FStringCacheIndex;
    FStringCacheIndex* GStringCacheIndex = nullptr;              // DAT_0658a814

    // FUN_06333bb0 (thiscall on the StringCache object at DAT_0640a800, which it never reads):
    // operator new of the index the first time an interned string is requested.
    void EnsureStringCacheIndex()
    {
        if (GStringCacheIndex == nullptr)
            GStringCacheIndex = new FStringCacheIndex();
    }

    // Shared by StringShutdown and the atexit destructor LAB_06333ac0. The pool and its cursors
    // stay.
    void DestroyStringCacheIndex()
    {
        if (GStringCacheIndex == nullptr)
            return;
        delete GStringCacheIndex;
        GStringCacheIndex = nullptr;
    }

    // The static StringCache object at DAT_0640a800. Its static initializer LAB_06333ab0 only
    // registers LAB_06333ac0 with atexit; this destructor is that registration.
    struct FStringCacheOwner
    {
        ~FStringCacheOwner()
        {
            DestroyStringCacheIndex();
        }
    };

    FStringCacheOwner GStringCacheOwner;

    // Port-only: which source put the strings into the pool, for one log line when the pool is
    // found full. Source 0 is everything not attributed to a client (the game's own data, the
    // whole of single player, the client process); 1..128 are the ids RemoteClient gives its
    // 128 connections. Per source: the strings copied into the pool (interned or temporary)
    // and the bytes they took. The source is per thread: the server dispatches client packets
    // on its own thread, and FLServer's window thread must not be counted against a client.
    const unsigned int StringCacheSourceCount = 129;

    struct FStringCacheTally
    {
        unsigned int Strings;
        unsigned int Bytes;
    };

    FStringCacheTally GStringCacheTally[StringCacheSourceCount];
    thread_local unsigned int GStringCacheSource = 0;
    bool GStringCacheFullReported = false;

    void CountStringCacheCopy(unsigned int Bytes)
    {
        FStringCacheTally& Tally = GStringCacheTally[GStringCacheSource];
        Tally.Strings += 1u;
        Tally.Bytes += Bytes;
    }

    // The first time a StringAlloc fails in a process: the bytes and strings of the game's own
    // data, of all clients, and of the (at most) three clients that took the most bytes.
    void ReportStringCacheFull(int Line)
    {
        if (GStringCacheFullReported)
            return;
        GStringCacheFullReported = true;

        unsigned int ClientStrings = 0;
        unsigned int ClientBytes = 0;
        unsigned int Top[3] = {0, 0, 0};
        for (unsigned int Source = 1; Source < StringCacheSourceCount; ++Source)
        {
            FStringCacheTally const& Tally = GStringCacheTally[Source];
            ClientStrings += Tally.Strings;
            ClientBytes += Tally.Bytes;
            if (Tally.Strings == 0)
                continue;
            unsigned int Candidate = Source;
            for (unsigned int Rank = 0; Rank < 3; ++Rank)
            {
                if (Top[Rank] == 0 || GStringCacheTally[Candidate].Bytes > GStringCacheTally[Top[Rank]].Bytes)
                {
                    unsigned int const Displaced = Top[Rank];
                    Top[Rank] = Candidate;
                    Candidate = Displaced;
                    if (Candidate == 0)
                        break;
                }
            }
        }

        // At most 62 + 2 x 52 characters: "; most from client 128: 4294967295 bytes in 4294967295
        // strings", then two ", client ..." parts.
        char Clients[192];
        Clients[0] = '\0';
        for (unsigned int Rank = 0; Rank < 3 && Top[Rank] != 0; ++Rank)
        {
            sprintf(Clients + strlen(Clients), "%s client %u: %u bytes in %u strings",
                    Rank == 0 ? "; most from" : ",", Top[Rank], GStringCacheTally[Top[Rank]].Bytes,
                    GStringCacheTally[Top[Rank]].Strings);
        }
        FDUMP(kFdumpError,
              "%s(%d) : *** ERROR: StringCache full: game data %u bytes in %u strings, clients %u bytes "
              "in %u strings%s",
              StringCacheSource, Line, GStringCacheTally[0].Bytes, GStringCacheTally[0].Strings, ClientBytes,
              ClientStrings, Clients);
    }
}

void __cdecl StringCacheSetSource(unsigned int ClientId)
{
    // Port-only (the original has no such function): RemoteClient.dll names the client whose
    // packet the server thread is handling, and 0 again afterwards; an id outside 1..128 counts
    // as 0.
    GStringCacheSource = ClientId < StringCacheSourceCount ? ClientId : 0u;
}

char* __cdecl StringAlloc(char const* Text, bool bTemporary)
{
    // 06333ca0.
    if (Text == nullptr || *Text == '\0')
        return GStringCachePool;

    if (bTemporary)
    {
        // Not interned: the copy goes directly below the top cursor.
        unsigned int const Length = (unsigned int)strlen(Text);
        if (Length + 1u > GStringCacheTop - GStringCacheBottom)
        {
            FDUMP(kFdumpError, "%s(%d) : *** ERROR: StringCache overflow! (%d KB)", StringCacheSource,
                  0xb9, 0x600);
            ReportStringCacheFull(0xb9);
            return GStringCachePool;
        }
        GStringCacheTop -= Length + 1u;
        char* const Copy = GStringCachePool + GStringCacheTop;
        memcpy(Copy, Text, Length + 1u);
        GStringCacheTemporaryCount += 1u;
        CountStringCacheCopy(Length + 1u);
        return Copy;
    }

    EnsureStringCacheIndex();
    FStringCacheIndex::iterator const Found = GStringCacheIndex->find(Text);
    if (Found != GStringCacheIndex->end() && Found->second != nullptr)
        return Found->second;

    unsigned int const Length = (unsigned int)strlen(Text);
    if (Length + 1u > GStringCacheTop - GStringCacheBottom)
    {
        FDUMP(kFdumpError, "%s(%d) : *** ERROR: StringCache overflow! (%d KB)", StringCacheSource,
              0xa9, 0x600);
        ReportStringCacheFull(0xa9);
        return GStringCachePool;
    }

    // Unique insert of {copy, 0}: an existing key (with a null value) keeps its node.
    char* const Copy = GStringCachePool + GStringCacheBottom;
    memcpy(Copy, Text, Length + 1u);
    std::pair<FStringCacheIndex::iterator, bool> const Inserted =
        GStringCacheIndex->insert(FStringCacheIndex::value_type(Copy, nullptr));
    Inserted.first->second = Copy;
    GStringCacheInternedCount += 1u;
    GStringCacheBottom = GStringCacheBottom + Length + 1u;
    CountStringCacheCopy(Length + 1u);
    return Copy;
}

void CacheString::clear()
{
    // 06333e30: the pool's shared empty string.
    Value = GStringCachePool;
}

void __cdecl StringShutdown()
{
    // 06333c70. The pool cursors are not reset, so later StringAlloc calls keep appending.
    DestroyStringCacheIndex();
}
