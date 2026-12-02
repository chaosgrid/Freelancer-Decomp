// The C runtime that movie.dll links statically: locks, character classification and locale
// conversion, the heap (including the small-block allocator), exit handling and the per-thread
// data block.
//
// The rest of the module calls these instead of the system CRT. The entry points it uses are
// declared in MovieRuntime.h.
//
// Retail: movie.dll, the statically linked C runtime.

#include "MovieRuntime.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <stdexcept>
#include <windows.h>
#include <float.h>
#include <signal.h>

static const int MOVIE_LOCK_COUNT = 0x30;
static CRITICAL_SECTION* g_MovieLockTable[MOVIE_LOCK_COUNT];
static CRITICAL_SECTION g_MovieLockIo;
static CRITICAL_SECTION g_MovieLockHeap;
static CRITICAL_SECTION g_MovieLockOnexit;
static CRITICAL_SECTION g_MovieLockAlloc;
static int g_MovieLocksReady = 0;

static HANDLE g_MovieCrtHeap = nullptr;
static int g_MovieHeapKind = 0;
static unsigned int g_MovieSbhThreshold = 0;
static int g_MovieStreamCount = 0;

static int g_MovieErrorMode = 0;
static int g_MovieAppType = 0;
static LPTOP_LEVEL_EXCEPTION_FILTER g_MovieSavedFilter = nullptr;
static void (__cdecl* g_MovieRuntimeHook)() = nullptr;
static int g_MovieExitInProgress = 0;
static int g_MovieExitMarked = 0;
static uint8_t g_MovieExitQuick = 0;

static void (__cdecl** g_MovieOnexitBegin)() = nullptr;
static void (__cdecl** g_MovieOnexitEnd)() = nullptr;

static void MovieAmsgExit(int runtimeError);
static void* MovieNhMalloc(unsigned int size, int nhFlag);
static void MovieHeapFree(void* block);

// FUN_06ad22e5. InitializeCriticalSection on the four static lock objects.
// Table 06add57c..06add63c. Slots: 1, 9, 0xD, 0x11.
static void MovieInitStaticLocks()
{
    if (g_MovieLocksReady != 0)
    {
        return;
    }
    g_MovieLockTable[1] = &g_MovieLockIo;
    g_MovieLockTable[9] = &g_MovieLockHeap;
    g_MovieLockTable[0x0D] = &g_MovieLockOnexit;
    g_MovieLockTable[0x11] = &g_MovieLockAlloc;
    InitializeCriticalSection(g_MovieLockTable[0x11]);
    InitializeCriticalSection(g_MovieLockTable[0x0D]);
    InitializeCriticalSection(g_MovieLockTable[9]);
    InitializeCriticalSection(g_MovieLockTable[1]);
    g_MovieLocksReady = 1;
}

// FUN_06ad23db. LeaveCriticalSection(table[index]).
static void MovieUnlock(int index)
{
    LeaveCriticalSection(g_MovieLockTable[index]);
}

// FUN_06ad237a. Create the CRITICAL_SECTION on first use, then enter it.
static void MovieLock(int index)
{
    CRITICAL_SECTION** slot = &g_MovieLockTable[index];
    if (*slot == nullptr)
    {
        CRITICAL_SECTION* created = (CRITICAL_SECTION*)MovieNhMalloc(0x18, 0);
        if (created == nullptr)
        {
            MovieAmsgExit(0x11);
        }
        MovieLock(0x11);
        if (*slot == nullptr)
        {
            InitializeCriticalSection(created);
            *slot = created;
        }
        else
        {
            MovieHeapFree(created);
        }
        MovieUnlock(0x11);
    }
    EnterCriticalSection(*slot);
}

// FUN_06ad157a. _lock(0xD).
static void MovieLockOnexit()
{
    MovieLock(0x0D);
}

// FUN_06ad1583. _unlock(0xD).
static void MovieUnlockOnexit()
{
    MovieUnlock(0x0D);
}

// FUN_06ad52bc. DAT_06ae1090 starts 0, so this returns 0 until a handler is stored.
static int (__cdecl* g_MovieNewHandler)(unsigned int) = nullptr;
static int g_MovieNewMode = 0;
static int g_MovieMbCodePage = 1;
static int g_MovieLocaleUseOs = 0;
static LONG g_MovieLocaleRefs = 0;
static int g_MovieLocaleOwned = 0;
static DWORD g_MovieTlsIndex = 0xFFFFFFFF;

static int* MovieErrnoSlot();

static int MovieCallNewHandler(unsigned int size)
{
    if (g_MovieNewHandler != nullptr && g_MovieNewHandler(size) != 0)
    {
        return 1;
    }
    return 0;
}

// Word at DAT_06add75a + byte*2. PTR_DAT_06add750 holds 06add75a.
// 0x20 is 0x48, 0x09..0x0D are 0x28, 0x00..0x1F and 0x7F are 0x20, '0'..'9' are 0x84.
// 'A'..'F' are 0x81, 'G'..'Z' are 0x01, 'a'..'f' are 0x82, 'g'..'z' are 0x02.
// 0x80..0xFF are 0. The other bytes below 0x80 are 0x10.
static uint16_t MovieCtypeWord(unsigned int byte)
{
    if (byte == 0x20)
    {
        return 0x48;
    }
    if (byte >= 0x09 && byte <= 0x0D)
    {
        return 0x28;
    }
    if (byte <= 0x1F || byte == 0x7F)
    {
        return 0x20;
    }
    if (byte >= (unsigned int)'0' && byte <= (unsigned int)'9')
    {
        return 0x84;
    }
    if (byte >= (unsigned int)'A' && byte <= (unsigned int)'F')
    {
        return 0x81;
    }
    if (byte >= (unsigned int)'G' && byte <= (unsigned int)'Z')
    {
        return 0x01;
    }
    if (byte >= (unsigned int)'a' && byte <= (unsigned int)'f')
    {
        return 0x82;
    }
    if (byte >= (unsigned int)'g' && byte <= (unsigned int)'z')
    {
        return 0x02;
    }
    if (byte >= 0x80 && byte <= 0xFF)
    {
        return 0;
    }
    return 0x10;
}

// FUN_06ad3817 for a byte (char+1 <= 0x100): load the ctype word, AND the mask.
// DAT_06addc10 starts at 1, so strtol's JLE path does this directly.
static unsigned int MovieCtypeMask(unsigned int byte, unsigned int mask)
{
    // Both the JLE path and FUN_06ad3817's byte path (char+1 <= 0x100) load this word.
    unsigned int word = (unsigned int)MovieCtypeWord(byte & 0xFF);
    if (g_MovieMbCodePage <= 1)
    {
        return word & mask;
    }
    return word & mask;
}

// FUN_06ad7b6b. DAT_06ae1128 caches the probe. DAT_06ae0f74 is the code page, image 0.
static int g_MovieLcMapKind = 0;
static unsigned int g_MovieLcCodePage = 0;

// FUN_06ad7d8f. Stop at a zero or after Count bytes. A zero returns the offset; otherwise Count.
static int MovieLcMapBound(const char* text, int count)
{
    const char* cursor = text;
    if (count != 0)
    {
        int remain = count - 1;
        for (;;)
        {
            if (*cursor == 0)
            {
                break;
            }
            cursor = cursor + 1;
            int mark = remain;
            remain = remain - 1;
            if (mark == 0)
            {
                break;
            }
        }
    }
    if (*cursor != 0)
    {
        return count;
    }
    return (int)(cursor - text);
}

// FUN_06ad7b6b. Mode 2 is LCMapStringA. Mode 1 (06ad7c1d) is MultiByteToWideChar, LCMapStringW, WideCharToMultiByte.
// FUN_06acf7c0 sizes the stack buffers. The filters at 06ad7c7b and 06ad7d2f return 1 and the handlers zero the pointer.
static int MovieLcMapString(unsigned int locale, unsigned int flags, const char* source, int sourceCount, char* dest, int destCount, unsigned int codePage, int multiFlag)
{
    if (g_MovieLcMapKind == 0)
    {
        if (LCMapStringW(0, 0x100, L"", 1, nullptr, 0) != 0)
        {
            g_MovieLcMapKind = 1;
        }
        else if (LCMapStringA(0, 0x100, "", 1, nullptr, 0) != 0)
        {
            g_MovieLcMapKind = 2;
        }
        else
        {
            return 0;
        }
    }
    if (sourceCount > 0)
    {
        sourceCount = MovieLcMapBound(source, sourceCount);
    }
    if (g_MovieLcMapKind == 2)
    {
        return LCMapStringA(locale, flags, source, sourceCount, dest, destCount);
    }
    if (g_MovieLcMapKind != 1)
    {
        return 0;
    }
    if (codePage == 0)
    {
        codePage = g_MovieLcCodePage;
    }
    int mbFlags = 1;
    if (multiFlag != 0)
    {
        mbFlags = 9;
    }
    int wideCount = MultiByteToWideChar((UINT)codePage, (DWORD)mbFlags, source, sourceCount, nullptr, 0);
    if (wideCount == 0)
    {
        return 0;
    }
    unsigned int wideBytes = ((unsigned int)wideCount * 2 + 3u) & ~3u;
    wchar_t* wide = nullptr;
    __try
    {
        wide = (wchar_t*)_alloca(wideBytes);
    }
    __except (1)
    {
        wide = nullptr;
    }
    if (wide == nullptr)
    {
        return 0;
    }
    if (MultiByteToWideChar((UINT)codePage, 1, source, sourceCount, wide, wideCount) == 0)
    {
        return 0;
    }
    int mapped = LCMapStringW(locale, flags, wide, wideCount, nullptr, 0);
    if (mapped == 0)
    {
        return 0;
    }
    if ((flags & 0x400) != 0)
    {
        if (destCount == 0)
        {
            return mapped;
        }
        if (mapped > destCount)
        {
            return 0;
        }
        if (LCMapStringW(locale, flags, wide, wideCount, (wchar_t*)dest, destCount) == 0)
        {
            return 0;
        }
        return mapped;
    }
    unsigned int outBytes = ((unsigned int)mapped * 2 + 3u) & ~3u;
    wchar_t* outWide = nullptr;
    __try
    {
        outWide = (wchar_t*)_alloca(outBytes);
    }
    __except (1)
    {
        outWide = nullptr;
    }
    if (outWide == nullptr)
    {
        return 0;
    }
    if (LCMapStringW(locale, flags, wide, wideCount, outWide, mapped) == 0)
    {
        return 0;
    }
    char* outBytesDest = nullptr;
    int outByteCount = 0;
    if (destCount != 0)
    {
        outBytesDest = dest;
        outByteCount = destCount;
    }
    int written = WideCharToMultiByte((UINT)codePage, 0x220, outWide, mapped, outBytesDest, outByteCount, nullptr, nullptr);
    if (written == 0)
    {
        return 0;
    }
    return written;
}

// FUN_06ad8c00. C locale is ASCII. Otherwise a lower-case ctype bit reaches LCMapString.
static unsigned int MovieCrtToUpperOs(unsigned int byte)
{
    if (g_MovieLocaleUseOs == 0)
    {
        if ((int)byte >= 0x61 && (int)byte <= 0x7A)
        {
            return byte - 0x20;
        }
        return byte;
    }
    if (byte < 0x100)
    {
        unsigned int low = (unsigned int)MovieCtypeWord(byte) & 0xFF;
        if ((low & 2) == 0)
        {
            return byte;
        }
    }
    unsigned int lead = (unsigned int)((int)byte >> 8);
    unsigned int high = (unsigned int)MovieCtypeWord(lead) >> 8;
    char bytes[4];
    bytes[0] = 0;
    bytes[1] = 0;
    bytes[2] = 0;
    bytes[3] = 0;
    int count = 1;
    if ((high & 0x80) != 0)
    {
        bytes[0] = (char)lead;
        bytes[1] = (char)byte;
        count = 2;
    }
    else
    {
        bytes[0] = (char)byte;
    }
    char out[4];
    out[0] = 0;
    out[1] = 0;
    out[2] = 0;
    out[3] = 0;
    int mapped = MovieLcMapString(g_MovieLocaleUseOs, 0x200, bytes, count, out, 3, 0, 1);
    if (mapped == 0)
    {
        return byte;
    }
    if (mapped == 1)
    {
        return (unsigned int)(unsigned char)out[0];
    }
    return ((unsigned int)(unsigned char)out[1] << 8) | (unsigned int)(unsigned char)out[0];
}

// FUN_06ad8b91. DAT_06ae0f64 == 0 subtracts 0x20 from 'a'..'z'. 06ad8baf locks and calls 06ad8c00.
static unsigned int MovieCrtToUpper(unsigned int byte)
{
    if (g_MovieLocaleUseOs == 0)
    {
        if ((int)byte >= 0x61 && (int)byte <= 0x7A)
        {
            return byte - 0x20;
        }
        return byte;
    }
    int held = 0;
    InterlockedIncrement(&g_MovieLocaleRefs);
    if (g_MovieLocaleOwned != 0)
    {
        InterlockedDecrement(&g_MovieLocaleRefs);
        MovieLock(0x13);
        held = 1;
    }
    unsigned int result = MovieCrtToUpperOs(byte);
    if (held != 0)
    {
        MovieUnlock(0x13);
    }
    else
    {
        InterlockedDecrement(&g_MovieLocaleRefs);
    }
    return result;
}

// FUN_06ad641e / FUN_06ad6435. The fourth argument pushed by 06ad641e is 0.
static int MovieCrtStrtol(const char* text, char** end, int base)
{
    unsigned int flags = 0;
    const char* cursor = text;
    unsigned int byte = (unsigned char)*cursor;
    cursor = cursor + 1;
    while (MovieCtypeMask(byte, 8) != 0)
    {
        byte = (unsigned char)*cursor;
        cursor = cursor + 1;
    }
    if (byte == (unsigned int)'-')
    {
        flags = flags | 2;
        byte = (unsigned char)*cursor;
        cursor = cursor + 1;
    }
    else if (byte == (unsigned int)'+')
    {
        byte = (unsigned char)*cursor;
        cursor = cursor + 1;
    }
    if (base < 0 || base == 1 || base > 0x24)
    {
        if (end != nullptr)
        {
            *end = (char*)text;
        }
        return 0;
    }
    if (base == 0)
    {
        if (byte != (unsigned int)'0')
        {
            base = 10;
        }
        else if (*cursor != 'x' && *cursor != 'X')
        {
            base = 8;
        }
        else
        {
            base = 16;
        }
    }
    if (base == 16 && byte == (unsigned int)'0' && (*cursor == 'x' || *cursor == 'X'))
    {
        byte = (unsigned char)cursor[1];
        cursor = cursor + 2;
    }
    unsigned int limit = 0xFFFFFFFF / (unsigned int)base;
    unsigned int value = 0;
    const char* start = text;
    for (;;)
    {
        unsigned int digit;
        if (MovieCtypeMask(byte, 4) != 0)
        {
            digit = byte - 0x30;
        }
        else if (MovieCtypeMask(byte, 0x103) == 0)
        {
            break;
        }
        else
        {
            digit = MovieCrtToUpper(byte) - 0x37;
        }
        if ((unsigned int)base <= digit)
        {
            break;
        }
        flags = flags | 8;
        if (value < limit || (value == limit && digit <= (0xFFFFFFFF % (unsigned int)base)))
        {
            value = value * (unsigned int)base + digit;
        }
        else
        {
            flags = flags | 4;
        }
        byte = (unsigned char)*cursor;
        cursor = cursor + 1;
    }
    cursor = cursor - 1;
    if ((flags & 8) == 0)
    {
        if (end != nullptr)
        {
            cursor = start;
        }
        value = 0;
    }
    else if ((flags & 4) != 0 || ((flags & 1) == 0 && (((flags & 2) != 0 && value > 0x80000000) || ((flags & 2) == 0 && value > 0x7FFFFFFF))))
    {
        *MovieErrnoSlot() = 0x22;
        if ((flags & 1) != 0)
        {
            value = 0xFFFFFFFF;
        }
        else
        {
            value = 0x7FFFFFFFu + ((flags & 2) != 0 ? 1u : 0u);
        }
    }
    if (end != nullptr)
    {
        *end = (char*)cursor;
    }
    if ((flags & 2) != 0)
    {
        return -(int)value;
    }
    return (int)value;
}

struct MovieSbhGroup
{
    uint32_t bitmapLo;
    uint32_t bitmapHi;
    uint32_t commitMap;
    uint8_t* region;
    uint8_t* header;
};

static MovieSbhGroup* g_MovieSbhGroups = nullptr;
static int g_MovieSbhCount = 0;
static int g_MovieSbhCapacity = 0;
static MovieSbhGroup* g_MovieSbhRover = nullptr;
static MovieSbhGroup* g_MovieSbhDecommit = nullptr;
static int g_MovieSbhDecommitRegion = 0;

static MovieSbhGroup* MovieSbhGrow();
static int MovieSbhCommit(MovieSbhGroup* group);

static uint32_t MovieSbhMask(int index)
{
    return 0x80000000 >> (index & 0x1F);
}

static void MovieSbhClearBit(MovieSbhGroup* group, uint8_t* header, int region, int bit)
{
    uint32_t clear = ~MovieSbhMask(bit);
    uint8_t* countByte = header + 4 + bit;
    if (bit < 0x20)
    {
        uint32_t* map = (uint32_t*)(header + 0x44 + region * 4);
        *map = *map & clear;
        *countByte = (uint8_t)(*countByte - 1);
        if (*countByte == 0)
        {
            group->bitmapLo = group->bitmapLo & clear;
        }
    }
    else
    {
        uint32_t* map = (uint32_t*)(header + 0xC4 + region * 4);
        *map = *map & clear;
        *countByte = (uint8_t)(*countByte - 1);
        if (*countByte == 0)
        {
            group->bitmapHi = group->bitmapHi & clear;
        }
    }
}

static void MovieSbhSetBit(MovieSbhGroup* group, uint8_t* header, int region, int bit)
{
    uint32_t set = MovieSbhMask(bit);
    uint8_t* countByte = header + 4 + bit;
    uint8_t previous = *countByte;
    *countByte = (uint8_t)(previous + 1);
    if (bit < 0x20)
    {
        if (previous == 0)
        {
            group->bitmapLo = group->bitmapLo | set;
        }
        uint32_t* map = (uint32_t*)(header + 0x44 + region * 4);
        *map = *map | set;
    }
    else
    {
        if (previous == 0)
        {
            group->bitmapHi = group->bitmapHi | set;
        }
        uint32_t* map = (uint32_t*)(header + 0xC4 + region * 4);
        *map = *map | set;
    }
}

// FUN_06ad4091. Allocate the group table (0x140 bytes) and set the threshold.
static int MovieSbhInit(unsigned int threshold)
{
    g_MovieSbhGroups = (MovieSbhGroup*)HeapAlloc(g_MovieCrtHeap, 0, 0x140);
    if (g_MovieSbhGroups == nullptr)
    {
        return 0;
    }
    g_MovieSbhDecommit = nullptr;
    g_MovieSbhCount = 0;
    g_MovieSbhRover = g_MovieSbhGroups;
    g_MovieSbhThreshold = threshold;
    g_MovieSbhCapacity = 0x10;
    return 1;
}

// FUN_06ad4736. Grow the group vector and reserve a 1MB region.
static MovieSbhGroup* MovieSbhGrow()
{
    if (g_MovieSbhCount == g_MovieSbhCapacity)
    {
        uint32_t bytes = (uint32_t)((g_MovieSbhCapacity * 5 + 0x50) * 4);
        void* grown = HeapReAlloc(g_MovieCrtHeap, 0, g_MovieSbhGroups, bytes);
        if (grown == nullptr)
        {
            return nullptr;
        }
        g_MovieSbhCapacity = g_MovieSbhCapacity + 0x10;
        g_MovieSbhGroups = (MovieSbhGroup*)grown;
    }
    MovieSbhGroup* group = g_MovieSbhGroups + g_MovieSbhCount;
    group->header = (uint8_t*)HeapAlloc(g_MovieCrtHeap, 8, 0x41C4);
    if (group->header == nullptr)
    {
        return nullptr;
    }
    group->region = (uint8_t*)VirtualAlloc(nullptr, 0x100000, 0x2000, 4);
    if (group->region == nullptr)
    {
        HeapFree(g_MovieCrtHeap, 0, group->header);
        return nullptr;
    }
    group->commitMap = 0xFFFFFFFF;
    group->bitmapLo = 0;
    group->bitmapHi = 0;
    g_MovieSbhCount = g_MovieSbhCount + 1;
    *(int32_t*)group->header = -1;
    return group;
}

// FUN_06ad47e7. Commit one 32KB page inside the reserved region.
static int MovieSbhCommit(MovieSbhGroup* group)
{
    uint8_t* header = group->header;
    int region = 0;
    int map = (int)group->commitMap;
    for (; map >= 0; map = map << 1)
    {
        region = region + 1;
    }
    uint8_t* desc = header + region * 0x204 + 0x144;
    uint8_t* list = desc;
    int left = 0x3F;
    do
    {
        *(int32_t*)(list + 8) = (int32_t)list;
        *(int32_t*)(list + 4) = (int32_t)list;
        list = list + 8;
        left = left - 1;
    } while (left != 0);

    uint8_t* page = group->region + region * 0x8000;
    if (VirtualAlloc(page, 0x8000, 0x1000, 4) == nullptr)
    {
        return -1;
    }
    uint8_t* cursor = page + 0x10;
    uint8_t* limit = page + 0x7000;
    uint8_t* next = cursor;
    if (page <= limit)
    {
        do
        {
            *(int32_t*)(cursor - 8) |= -1;
            *(int32_t*)(cursor + 0xFEC) |= -1;
            *(int32_t*)(cursor - 4) = 0xFF0;
            *(int32_t*)cursor = (int32_t)(cursor + 0xFFC);
            *(int32_t*)(cursor + 4) = (int32_t)(cursor - 0x1004);
            *(int32_t*)(cursor + 0xFE8) = 0xFF0;
            next = cursor + 0xFF0;
            cursor = cursor + 0x1000;
            if (next > limit)
            {
                break;
            }
        } while (next <= limit);
    }
    *(int32_t*)(desc + 0x1FC) = (int32_t)(page + 0x0C);
    *(int32_t*)(page + 0x14) = (int32_t)(desc + 0x1F8);
    *(int32_t*)(desc + 0x200) = (int32_t)(page + 0x700C);
    *(int32_t*)(page + 0x7010) = (int32_t)(desc + 0x1F8);
    *(uint32_t*)(header + 0x44 + region * 4) = 0;
    *(uint32_t*)(header + 0xC4 + region * 4) = 1;
    uint8_t count = *(header + 0x43);
    *(header + 0x43) = (uint8_t)(count + 1);
    if (count == 0)
    {
        group->bitmapHi = group->bitmapHi | 1;
    }
    group->commitMap = group->commitMap & ~MovieSbhMask(region);
    return region;
}

// FUN_06ad442d. V6 small-block allocate.
static void* MovieSbhAlloc(unsigned int size)
{
    MovieSbhGroup* end = g_MovieSbhGroups + g_MovieSbhCount;
    uint32_t rounded = (size + 0x17) & 0xFFFFFFF0;
    int index = (int)(rounded >> 4) - 1;
    uint32_t maskLo;
    uint32_t maskHi;
    if (index < 0x20)
    {
        maskLo = 0xFFFFFFFF >> (index & 0x1F);
        maskHi = 0xFFFFFFFF;
    }
    else
    {
        maskHi = 0xFFFFFFFF >> ((index - 0x20) & 0x1F);
        maskLo = 0;
    }

    MovieSbhGroup* group = g_MovieSbhRover;
    while (group < end && (group->bitmapHi & maskHi) == 0 && (group->bitmapLo & maskLo) == 0)
    {
        group = group + 1;
    }
    if (group == end)
    {
        MovieSbhGroup* rover = g_MovieSbhRover;
        group = g_MovieSbhGroups;
        while (group < rover && (group->bitmapHi & maskHi) == 0 && (group->bitmapLo & maskLo) == 0)
        {
            group = group + 1;
        }
        if (group == rover)
        {
            group = g_MovieSbhGroups;
            while (group < end && group->commitMap == 0)
            {
                group = group + 1;
            }
            if (group == end)
            {
                group = g_MovieSbhGroups;
                while (group < rover && group->commitMap == 0)
                {
                    group = group + 1;
                }
                if (group == rover)
                {
                    group = MovieSbhGrow();
                    if (group == nullptr)
                    {
                        return nullptr;
                    }
                }
            }
            int region = MovieSbhCommit(group);
            *(int32_t*)group->header = region;
            if (*(int32_t*)group->header == -1)
            {
                return nullptr;
            }
        }
    }

    uint8_t* header = group->header;
    int region = *(int32_t*)header;
    uint32_t* loMaps = (uint32_t*)(header + 0x44);
    uint32_t* hiMaps = (uint32_t*)(header + 0xC4);
    if (region == -1 || ((hiMaps[region] & maskHi) == 0 && (loMaps[region] & maskLo) == 0))
    {
        region = 0;
        if ((hiMaps[0] & maskHi) == 0 && (loMaps[0] & maskLo) == 0)
        {
            do
            {
                region = region + 1;
            } while ((hiMaps[region] & maskHi) == 0 && (loMaps[region] & maskLo) == 0);
        }
    }

    int32_t* desc = (int32_t*)(header + 0x144 + region * 0x204);
    int bit = 0;
    uint32_t bits = loMaps[region] & maskLo;
    if (bits == 0)
    {
        bits = hiMaps[region] & maskHi;
        bit = 0x20;
    }
    while ((int32_t)bits >= 0)
    {
        bits = bits << 1;
        bit = bit + 1;
    }

    int32_t* block = (int32_t*)desc[bit * 2 + 1];
    int remain = *block - (int)rounded;
    int newIndex = (remain >> 4) - 1;
    if (newIndex > 0x3F)
    {
        newIndex = 0x3F;
    }
    g_MovieSbhRover = group;
    if (newIndex != bit)
    {
        if (block[1] == block[2])
        {
            MovieSbhClearBit(group, header, region, bit);
        }
        *(int32_t*)(block[2] + 4) = block[1];
        *(int32_t*)(block[1] + 8) = block[2];
        if (remain != 0)
        {
            int32_t* head = desc + newIndex * 2;
            block[1] = head[1];
            block[2] = (int32_t)head;
            head[1] = (int32_t)block;
            *(int32_t*)(block[1] + 8) = (int32_t)block;
            if (block[1] == block[2])
            {
                MovieSbhSetBit(group, header, region, newIndex);
            }
        }
    }
    if (remain != 0)
    {
        *block = remain;
        *(int32_t*)((uint8_t*)block + remain - 4) = remain;
    }
    int32_t* user = (int32_t*)((uint8_t*)block + remain);
    *user = (int32_t)rounded + 1;
    *(int32_t*)((uint8_t*)user + rounded - 4) = (int32_t)rounded + 1;
    int32_t count = *desc;
    *desc = count + 1;
    if (count == 0 && group == g_MovieSbhDecommit && region == g_MovieSbhDecommitRegion)
    {
        g_MovieSbhDecommit = nullptr;
    }
    *(int32_t*)header = region;
    return user + 1;
}

// FUN_06ad40d9. Group whose 1MB region contains the pointer, or null.
static MovieSbhGroup* MovieSbhFind(void* block)
{
    MovieSbhGroup* group = g_MovieSbhGroups;
    MovieSbhGroup* end = g_MovieSbhGroups + g_MovieSbhCount;
    while (group < end)
    {
        uint32_t delta = (uint32_t)((uint8_t*)block - group->region);
        if (delta < 0x100000)
        {
            return group;
        }
        group = group + 1;
    }
    return nullptr;
}

// FUN_06ad4104. Return a V6 block to its size class.
static void MovieSbhFree(MovieSbhGroup* group, void* block)
{
    uint8_t* header = group->header;
    int32_t* front = (int32_t*)((uint8_t*)block - 4);
    int region = (int)(((uint8_t*)block - group->region) >> 15);
    int32_t* desc = (int32_t*)(header + region * 0x204 + 0x144);
    uint32_t headerWord = (uint32_t)*front;
    uint32_t size = headerWord - 1;
    if ((size & 1) != 0)
    {
        return;
    }
    uint32_t nextWord = *(uint32_t*)((uint8_t*)front + size);
    uint32_t prevWord = *(uint32_t*)((uint8_t*)block - 8);
    int32_t* chunk = front;
    int nextIndex = 0;
    if ((nextWord & 1) == 0)
    {
        int classIndex = ((int)nextWord >> 4) - 1;
        if (classIndex > 0x3F)
        {
            classIndex = 0x3F;
        }
        int32_t* nextBlock = (int32_t*)((uint8_t*)front + size);
        if (nextBlock[1] == nextBlock[2])
        {
            MovieSbhClearBit(group, header, region, classIndex);
        }
        size = size + nextWord;
        *(int32_t*)(nextBlock[2] + 4) = nextBlock[1];
        *(int32_t*)(nextBlock[1] + 8) = nextBlock[2];
        nextIndex = ((int)size >> 4) - 1;
    }
    else
    {
        nextIndex = ((int)size >> 4) - 1;
    }
    if (nextIndex > 0x3F)
    {
        nextIndex = 0x3F;
    }
    int prevIndex = nextIndex;
    if ((prevWord & 1) == 0)
    {
        chunk = (int32_t*)((uint8_t*)front - prevWord);
        prevIndex = ((int)prevWord >> 4) - 1;
        if (prevIndex > 0x3F)
        {
            prevIndex = 0x3F;
        }
        size = size + prevWord;
        nextIndex = ((int)size >> 4) - 1;
        if (nextIndex > 0x3F)
        {
            nextIndex = 0x3F;
        }
        if (prevIndex != nextIndex)
        {
            if (chunk[1] == chunk[2])
            {
                MovieSbhClearBit(group, header, region, prevIndex);
            }
            *(int32_t*)(chunk[2] + 4) = chunk[1];
            *(int32_t*)(chunk[1] + 8) = chunk[2];
        }
    }
    if (((prevWord & 1) != 0) || (prevIndex != nextIndex))
    {
        int32_t* head = desc + nextIndex * 2;
        chunk[1] = head[1];
        chunk[2] = (int32_t)head;
        head[1] = (int32_t)chunk;
        *(int32_t*)(chunk[1] + 8) = (int32_t)chunk;
        if (chunk[1] == chunk[2])
        {
            MovieSbhSetBit(group, header, region, nextIndex);
        }
    }
    *chunk = (int32_t)size;
    *(int32_t*)((uint8_t*)chunk + size - 4) = (int32_t)size;
    *desc = *desc - 1;
    if (*desc != 0)
        return;

    if (g_MovieSbhDecommit != nullptr)
    {
        VirtualFree(g_MovieSbhDecommit->region + g_MovieSbhDecommitRegion * 0x8000, 0x8000, 0x4000);
        g_MovieSbhDecommit->commitMap = g_MovieSbhDecommit->commitMap | MovieSbhMask(g_MovieSbhDecommitRegion);
        *(uint32_t*)(g_MovieSbhDecommit->header + 0xC4 + g_MovieSbhDecommitRegion * 4) = 0;
        uint8_t hiCount = *(g_MovieSbhDecommit->header + 0x43);
        *(g_MovieSbhDecommit->header + 0x43) = (uint8_t)(hiCount - 1);
        if (*(g_MovieSbhDecommit->header + 0x43) == 0)
        {
            g_MovieSbhDecommit->bitmapHi = g_MovieSbhDecommit->bitmapHi & 0xFFFFFFFE;
        }
        if (g_MovieSbhDecommit->commitMap == 0xFFFFFFFF)
        {
            VirtualFree(g_MovieSbhDecommit->region, 0, 0x8000);
            HeapFree(g_MovieCrtHeap, 0, g_MovieSbhDecommit->header);
            MovieSbhGroup* next = g_MovieSbhDecommit + 1;
            int tailBytes = (int)((g_MovieSbhGroups + g_MovieSbhCount) - next) * (int)sizeof(MovieSbhGroup);
            if (tailBytes > 0)
            {
                memmove(g_MovieSbhDecommit, next, (size_t)tailBytes);
            }
            g_MovieSbhCount = g_MovieSbhCount - 1;
            if (g_MovieSbhDecommit < group)
            {
                group = group - 1;
            }
            g_MovieSbhRover = g_MovieSbhGroups;
        }
    }
    g_MovieSbhDecommit = group;
    g_MovieSbhDecommitRegion = region;
}

// FUN_06ad2b38. Byte at NT headers + 0x1A (MajorLinkerVersion).
static void MovieReadLinkerVersion(uint8_t* out)
{
    *(uint32_t*)out = 0;
    uint8_t* image = (uint8_t*)GetModuleHandleA(nullptr);
    if (*(uint16_t*)image != 0x5A4D)
    {
        return;
    }
    int32_t lfaNew = *(int32_t*)(image + 0x3C);
    if (lfaNew == 0)
    {
        return;
    }
    uint8_t* nt = image + lfaNew;
    out[0] = nt[0x1A];
    out[1] = nt[0x1B];
}

static void MovieUpperAscii(char* text)
{
    while (*text != 0)
    {
        if (*text >= 'a' && *text <= 'z')
        {
            *text = (char)(*text - 0x20);
        }
        text = text + 1;
    }
}

// FUN_06ad2b65. NT major >= 5 returns 1. Else the environment override, else 2 or 3.
static int MovieChooseHeapKind()
{
    OSVERSIONINFOEXA version;
    memset(&version, 0, sizeof(version));
    version.dwOSVersionInfoSize = 0x94;
#pragma warning(suppress: 4996)
    if (GetVersionExA((OSVERSIONINFOA*)&version) != 0)
    {
        if (version.dwPlatformId == 2 && version.dwMajorVersion >= 5)
        {
            return 1;
        }
    }

    char env[0x1090];
    char module[MAX_PATH];
    DWORD got = GetEnvironmentVariableA("__MSVCRT_HEAP_SELECT", env, 0x1090);
    if (got == 0)
    {
        uint8_t linker[4];
        MovieReadLinkerVersion(linker);
        if (linker[0] < 6)
        {
            return 2;
        }
        return 3;
    }
    MovieUpperAscii(env);
    char* value = env;
    if (strncmp(env, "__GLOBAL_HEAP_SELECTED", 0x16) != 0)
    {
        memset(module, 0, sizeof(module));
        GetModuleFileNameA(nullptr, module, MAX_PATH);
        if (module[0] != 0)
        {
            MovieUpperAscii(module);
        }
        value = strstr(env, module);
        if (value == nullptr)
        {
            uint8_t linker[4];
            MovieReadLinkerVersion(linker);
            if (linker[0] < 6)
            {
                return 2;
            }
            return 3;
        }
    }
    char* comma = strchr(value, ',');
    if (comma == nullptr)
    {
        uint8_t linker[4];
        MovieReadLinkerVersion(linker);
        if (linker[0] < 6)
        {
            return 2;
        }
        return 3;
    }
    char* number = comma + 1;
    char* scan = number;
    while (*scan != 0)
    {
        if (*scan == ';')
        {
            *scan = 0;
            break;
        }
        scan = scan + 1;
    }
    int kind = MovieCrtStrtol(number, nullptr, 10);
    if (kind == 1 || kind == 2 || kind == 3)
    {
        return kind;
    }
    uint8_t linker[4];
    MovieReadLinkerVersion(linker);
    if (linker[0] < 6)
    {
        return 2;
    }
    return 3;
}

struct MovieOldSbhDesc
{
    MovieOldSbhDesc* next;
    MovieOldSbhDesc* prev;
    uint32_t* rover;
    uint32_t* commitCursor;
    uint8_t* region;
    uint8_t* regionLimit;
    uint32_t pageInfo[0x800];
    uint32_t pastEnd[2];
};

static MovieOldSbhDesc g_MovieOldSbhFirst;
static MovieOldSbhDesc* g_MovieOldSbhRover = nullptr;
static int g_MovieOldSbhFullPages = 0;
static int g_MovieOldSbhImageReady = 0;

static uint8_t* MovieOldSbhSentinelValue()
{
    return (uint8_t*)(uintptr_t)0xFFFFFFFF;
}

// Image: next/prev of 06addc50 point at themselves, and the region dword is -1.
static void MovieOldSbhImage()
{
    if (g_MovieOldSbhImageReady != 0)
    {
        return;
    }
    g_MovieOldSbhFirst.next = &g_MovieOldSbhFirst;
    g_MovieOldSbhFirst.prev = &g_MovieOldSbhFirst;
    g_MovieOldSbhFirst.region = MovieOldSbhSentinelValue();
    g_MovieOldSbhFirst.regionLimit = MovieOldSbhSentinelValue();
    g_MovieOldSbhRover = &g_MovieOldSbhFirst;
    g_MovieOldSbhImageReady = 1;
}

// FUN_06ad4d1c. MEM_RELEASE the region. The static descriptor's region is set back to -1.
static void MovieOldSbhRelease(MovieOldSbhDesc* desc)
{
    VirtualFree(desc->region, 0, 0x8000);
    if (g_MovieOldSbhRover == desc)
    {
        g_MovieOldSbhRover = desc->prev;
    }
    if (desc != &g_MovieOldSbhFirst)
    {
        desc->prev->next = desc->next;
        desc->next->prev = desc->prev;
        HeapFree(g_MovieCrtHeap, 0, desc);
        return;
    }
    desc->region = MovieOldSbhSentinelValue();
}

// FUN_06ad4d72. Decommit full 4KB pages, up to Limit of them, walking the descriptor list backward.
static void MovieOldSbhTrim(int limit)
{
    MovieOldSbhImage();
    MovieOldSbhDesc* desc = g_MovieOldSbhFirst.prev;
    for (;;)
    {
        if (desc->region != MovieOldSbhSentinelValue())
        {
            int freed = 0;
            uint32_t* pair = (uint32_t*)((uint8_t*)desc + 0x2010);
            int pageOff = 0x3FF000;
            for (;;)
            {
                if (pair[0] == 0xF0 && VirtualFree(desc->region + pageOff, 0x1000, 0x4000) != 0)
                {
                    pair[0] = 0xFFFFFFFF;
                    g_MovieOldSbhFullPages = g_MovieOldSbhFullPages - 1;
                    if (desc->commitCursor == nullptr || desc->commitCursor > pair)
                    {
                        desc->commitCursor = pair;
                    }
                    freed = freed + 1;
                    limit = limit - 1;
                    if (limit == 0)
                    {
                        break;
                    }
                }
                pageOff = pageOff - 0x1000;
                pair = pair - 2;
                if (pageOff < 0)
                {
                    break;
                }
            }
            MovieOldSbhDesc* current = desc;
            desc = desc->prev;
            if (freed != 0 && current->pageInfo[0] == 0xFFFFFFFF)
            {
                uint32_t* scan = (uint32_t*)((uint8_t*)current + 0x20);
                int count = 1;
                while (count < 0x400 && *scan == 0xFFFFFFFF)
                {
                    count = count + 1;
                    scan = scan + 2;
                }
                if (count == 0x400)
                {
                    MovieOldSbhRelease(current);
                }
            }
        }
        if (desc == g_MovieOldSbhFirst.prev)
        {
            return;
        }
        if (limit <= 0)
        {
            return;
        }
    }
}

// FUN_06ad4bd8. Reserve 4MB and commit the first 64KB. Region == -1 reuses the static descriptor.
static MovieOldSbhDesc* MovieOldSbhInit()
{
    MovieOldSbhImage();
    MovieOldSbhDesc* desc = nullptr;
    if (g_MovieOldSbhFirst.region == MovieOldSbhSentinelValue())
    {
        desc = &g_MovieOldSbhFirst;
    }
    else
    {
        desc = (MovieOldSbhDesc*)HeapAlloc(g_MovieCrtHeap, 0, 0x2020);
        if (desc == nullptr)
        {
            return nullptr;
        }
    }
    uint8_t* region = (uint8_t*)VirtualAlloc(nullptr, 0x400000, 0x2000, 4);
    if (region == nullptr)
    {
        if (desc != &g_MovieOldSbhFirst)
        {
            HeapFree(g_MovieCrtHeap, 0, desc);
        }
        return nullptr;
    }
    if (VirtualAlloc(region, 0x10000, 0x1000, 4) == nullptr)
    {
        VirtualFree(region, 0, 0x8000);
        if (desc != &g_MovieOldSbhFirst)
        {
            HeapFree(g_MovieCrtHeap, 0, desc);
        }
        return nullptr;
    }
    if (desc == &g_MovieOldSbhFirst)
    {
        if (desc->next == nullptr)
        {
            desc->next = desc;
        }
        if (desc->prev == nullptr)
        {
            desc->prev = desc;
        }
    }
    else
    {
        desc->next = &g_MovieOldSbhFirst;
        desc->prev = g_MovieOldSbhFirst.prev;
        g_MovieOldSbhFirst.prev = desc;
        desc->prev->next = desc;
    }
    desc->regionLimit = region + 0x400000;
    uint32_t* pair = (uint32_t*)((uint8_t*)desc + 0x18);
    desc->commitCursor = (uint32_t*)((uint8_t*)desc + 0x98);
    desc->region = region;
    desc->rover = pair;
    int index = 0;
    do
    {
        int atLeast = 0;
        if (index >= 0x10)
        {
            atLeast = 1;
        }
        int value = ((atLeast - 1) & 0xF1) - 1;
        pair[0] = (uint32_t)value;
        pair[1] = 0xF1;
        pair = pair + 2;
        index = index + 1;
    } while (index < 0x400);
    memset(region, 0, 0x10000);
    uint8_t* page = region;
    while (page < desc->region + 0x10000)
    {
        page[0xF8] = (uint8_t)(page[0xF8] | 0xFF);
        *(uint8_t**)page = page + 8;
        *(uint32_t*)(page + 4) = 0xF0;
        page = page + 0x1000;
    }
    return desc;
}

// FUN_06ad4e34. Descriptor and page that own the pointer, plus the class byte inside the page.
static uint8_t* MovieOldSbhFind(void* block, MovieOldSbhDesc** outDesc, uint8_t** outPage)
{
    MovieOldSbhImage();
    MovieOldSbhDesc* start = &g_MovieOldSbhFirst;
    MovieOldSbhDesc* desc = start;
    for (;;)
    {
        if ((uint8_t*)block > desc->region && (uint8_t*)block < desc->regionLimit)
        {
            break;
        }
        desc = desc->next;
        if (desc == start)
        {
            return nullptr;
        }
    }
    if (((uintptr_t)block & 0xF) != 0)
    {
        return nullptr;
    }
    uintptr_t pageBits = (uintptr_t)block & ~(uintptr_t)0xFFF;
    if (((uintptr_t)block & 0xFFF) < 0x100)
    {
        return nullptr;
    }
    *outDesc = desc;
    *outPage = (uint8_t*)pageBits;
    int delta = (int)((uintptr_t)block - pageBits) - 0x100;
    return (uint8_t*)pageBits + 8 + (delta >> 4);
}

// FUN_06ad4e8b. Add the freed class back onto the page and trim after 0x20 full pages.
static void MovieOldSbhFree(MovieOldSbhDesc* desc, uint8_t* page, uint8_t* header)
{
    int index = (int)((page - desc->region) >> 12);
    uint32_t* pair = (uint32_t*)((uint8_t*)desc + 0x18) + (index * 2);
    pair[0] = pair[0] + *header;
    *header = 0;
    pair[1] = 0xF1;
    if (pair[0] == 0xF0)
    {
        g_MovieOldSbhFullPages = g_MovieOldSbhFullPages + 1;
        if (g_MovieOldSbhFullPages == 0x20)
        {
            MovieOldSbhTrim(0x10);
        }
    }
}

// 06ad51eb. User pointer from the class byte: (header + 8) << 4 - page * 15.
static uint8_t* MovieOldSbhUser(uint8_t* page, uint8_t* header)
{
    uintptr_t encoded = ((uintptr_t)(header + 8) << 4) - ((uintptr_t)page * 15);
    return (uint8_t*)encoded;
}

// FUN_06ad50d8. Carve Class bytes out of one committed page. 0 means this page cannot.
static uint8_t* MovieOldSbhCarve(uint8_t* page, unsigned int freeCount, unsigned int classValue)
{
    unsigned int run = *(uint32_t*)(page + 4);
    uint8_t* cursor = *(uint8_t**)page;
    uint8_t* sentinel = page + 0xF8;
    uint8_t* start = cursor;
    if (run >= classValue)
    {
        uint8_t* next = cursor + classValue;
        *cursor = (uint8_t)classValue;
        if (next < sentinel)
        {
            *(uint8_t**)page = next;
            *(uint32_t*)(page + 4) = run - classValue;
        }
        else
        {
            *(uint32_t*)(page + 4) = 0;
            *(uint8_t**)page = page + 8;
        }
        return MovieOldSbhUser(page, cursor);
    }
    uint8_t* at = cursor;
    if (*(cursor + run) != 0)
    {
        at = cursor + run;
    }
    while (at + classValue < sentinel)
    {
        if (*at != 0)
        {
            at = at + *at;
            continue;
        }
        unsigned int zeros = 1;
        uint8_t* scan = at + 1;
        while (*scan == 0)
        {
            scan = scan + 1;
            zeros = zeros + 1;
        }
        if (zeros >= classValue)
        {
            uint8_t* end = at + classValue;
            if (end < sentinel)
            {
                *(uint8_t**)page = end;
                *(uint32_t*)(page + 4) = zeros - classValue;
            }
            else
            {
                *(uint32_t*)(page + 4) = 0;
                *(uint8_t**)page = page + 8;
            }
            *at = (uint8_t)classValue;
            return MovieOldSbhUser(page, at);
        }
        if (at == start)
        {
            *(uint32_t*)(page + 4) = zeros;
        }
        else
        {
            freeCount = freeCount - zeros;
            if (freeCount < classValue)
            {
                return nullptr;
            }
        }
        at = scan;
    }
    uint8_t* pos = page + 8;
    while (pos < start)
    {
        if (pos + classValue >= sentinel)
        {
            return nullptr;
        }
        if (*pos != 0)
        {
            pos = pos + *pos;
            continue;
        }
        unsigned int zeros = 1;
        uint8_t* scan = pos + 1;
        while (*scan == 0)
        {
            scan = scan + 1;
            zeros = zeros + 1;
        }
        if (zeros >= classValue)
        {
            uint8_t* end = pos + classValue;
            if (end < sentinel)
            {
                *(uint8_t**)page = end;
                *(uint32_t*)(page + 4) = zeros - classValue;
            }
            else
            {
                *(uint32_t*)(page + 4) = 0;
                *(uint8_t**)page = page + 8;
            }
            *pos = (uint8_t)classValue;
            return MovieOldSbhUser(page, pos);
        }
        freeCount = freeCount - zeros;
        if (freeCount < classValue)
        {
            return nullptr;
        }
        pos = scan;
    }
    return nullptr;
}

// FUN_06ad4ed0. Class is the size already shifted right by 4. A miss is 0.
static uint8_t* MovieOldSbhAlloc(unsigned int classValue)
{
    MovieOldSbhImage();
    MovieOldSbhDesc* start = g_MovieOldSbhRover;
    MovieOldSbhDesc* desc = start;
    for (;;)
    {
        if (desc->region != MovieOldSbhSentinelValue())
        {
            uint32_t* end = (uint32_t*)((uint8_t*)desc + 0x2018);
            uint32_t* pair = desc->rover;
            if ((uint8_t*)pair < (uint8_t*)end)
            {
                int byteOff = (int)((uint8_t*)pair - (uint8_t*)desc) - 0x18;
                uint8_t* page = desc->region + ((byteOff >> 3) << 12);
                while ((uint8_t*)pair < (uint8_t*)end)
                {
                    if ((int)pair[0] >= (int)classValue && pair[1] > classValue)
                    {
                        uint8_t* block = MovieOldSbhCarve(page, pair[0], classValue);
                        if (block != nullptr)
                        {
                            g_MovieOldSbhRover = desc;
                            pair[0] = pair[0] - classValue;
                            desc->rover = pair;
                            return block;
                        }
                        pair[1] = classValue;
                    }
                    pair = pair + 2;
                    page = page + 0x1000;
                }
            }
            uint32_t* stop = desc->rover;
            pair = (uint32_t*)((uint8_t*)desc + 0x18);
            uint8_t* page = desc->region;
            while ((uint8_t*)pair < (uint8_t*)stop)
            {
                if ((int)pair[0] >= (int)classValue && pair[1] > classValue)
                {
                    uint8_t* block = MovieOldSbhCarve(page, pair[0], classValue);
                    if (block != nullptr)
                    {
                        g_MovieOldSbhRover = desc;
                        pair[0] = pair[0] - classValue;
                        desc->rover = pair;
                        return block;
                    }
                    pair[1] = classValue;
                }
                page = page + 0x1000;
                pair = pair + 2;
            }
        }
        desc = desc->next;
        if (desc == start)
        {
            break;
        }
    }

    MovieOldSbhDesc* first = &g_MovieOldSbhFirst;
    desc = first;
    for (;;)
    {
        if (desc->region != MovieOldSbhSentinelValue() && desc->commitCursor != nullptr)
        {
            break;
        }
        desc = desc->next;
        if (desc != first)
            continue;

        MovieOldSbhDesc* created = MovieOldSbhInit();
        if (created == nullptr)
        {
            return nullptr;
        }
        uint8_t* page = created->region;
        page[8] = (uint8_t)classValue;
        *(uint8_t**)page = page + classValue + 8;
        *(uint32_t*)(page + 4) = 0xF0 - classValue;
        g_MovieOldSbhRover = created;
        uint32_t* firstPair = (uint32_t*)((uint8_t*)created + 0x18);
        firstPair[0] = firstPair[0] - (unsigned int)(uint8_t)classValue;
        return page + 0x100;
    }

    uint32_t* cursor = desc->commitCursor;
    int count = 0;
    int byteOff = (int)((uint8_t*)cursor - (uint8_t*)desc) - 0x18;
    uint8_t* page = desc->region + ((byteOff >> 3) << 12);
    uint32_t* scan = cursor;
    if (*scan == 0xFFFFFFFF)
    {
        while (count < 0x10)
        {
            scan = scan + 2;
            count = count + 1;
            if (*scan != 0xFFFFFFFF)
            {
                break;
            }
        }
    }
    unsigned int bytes = (unsigned int)count << 12;
    if (VirtualAlloc(page, bytes, 0x1000, 4) != page)
    {
        return nullptr;
    }
    memset(page, 0, bytes);
    uint32_t* info = cursor;
    if (count > 0)
    {
        uint8_t* header = page + 4;
        int left = count;
        do
        {
            header[0xF4] = (uint8_t)(header[0xF4] | 0xFF);
            *(uint8_t**)(header - 4) = header + 4;
            *(uint32_t*)header = 0xF0;
            info[0] = 0xF0;
            info[1] = 0xF1;
            header = header + 0x1000;
            info = info + 2;
            left = left - 1;
        } while (left != 0);
    }
    g_MovieOldSbhRover = desc;
    uint32_t* limit = (uint32_t*)((uint8_t*)desc + 0x2018);
    uint32_t* nextFree = info;
    while ((uint8_t*)nextFree < (uint8_t*)limit)
    {
        if (*nextFree == 0xFFFFFFFF)
        {
            break;
        }
        nextFree = nextFree + 2;
    }
    if ((uint8_t*)nextFree < (uint8_t*)limit)
    {
        desc->commitCursor = nextFree;
    }
    else
    {
        desc->commitCursor = nullptr;
    }
    page[8] = (uint8_t)classValue;
    desc->rover = cursor;
    cursor[0] = cursor[0] - classValue;
    *(uint32_t*)(page + 4) = *(uint32_t*)(page + 4) - classValue;
    *(uint8_t**)page = page + classValue + 8;
    return page + 0x100;
}

// FUN_06ad2cad. HeapCreate, then the small-block init when the kind is 2 or 3.
static int MovieHeapInit(int serializeFlag)
{
    DWORD options = 0;
    if (serializeFlag == 0)
    {
        options = 1;
    }
    HANDLE heap = HeapCreate(options, 0x1000, 0);
    g_MovieCrtHeap = heap;
    if (heap == nullptr)
    {
        return 0;
    }
    int kind = MovieChooseHeapKind();
    g_MovieHeapKind = kind;
    if (kind == 3)
    {
        if (MovieSbhInit(0x3F8) == 0)
        {
            HeapDestroy(g_MovieCrtHeap);
            return 0;
        }
    }
    else if (kind == 2)
    {
        if (MovieOldSbhInit() == nullptr)
        {
            HeapDestroy(g_MovieCrtHeap);
            return 0;
        }
    }
    return 1;
}

// FUN_06ad2d0a. Kind 3 releases each region and the group table. Kind 2 walks the descriptor ring. Then HeapDestroy.
static void MovieHeapShutdown()
{
    if (g_MovieHeapKind == 3)
    {
        if (g_MovieSbhCount > 0)
        {
            int index = 0;
            while (index < g_MovieSbhCount)
            {
                MovieSbhGroup* group = g_MovieSbhGroups + index;
                VirtualFree(group->region, 0x100000, 0x4000);
                VirtualFree(group->region, 0, 0x8000);
                HeapFree(g_MovieCrtHeap, 0, group->header);
                index = index + 1;
            }
        }
        HeapFree(g_MovieCrtHeap, 0, g_MovieSbhGroups);
    }
    else if (g_MovieHeapKind == 2)
    {
        MovieOldSbhImage();
        MovieOldSbhDesc* head = &g_MovieOldSbhFirst;
        MovieOldSbhDesc* cursor = head;
        do
        {
            if (cursor->region != nullptr)
            {
                VirtualFree(cursor->region, 0, 0x8000);
            }
            cursor = cursor->next;
        }
        while (cursor != head);
    }
    HeapDestroy(g_MovieCrtHeap);
}

static unsigned int MovieRoundHeapSize(unsigned int size)
{
    if (size == 0)
    {
        size = 1;
    }
    size = size + 0x0F;
    size = (size & 0xFFFFFF00) | (size & 0xF0);
    return size;
}

// FUN_06ad0991. Mode 1 (NT >= 5) is HeapAlloc. Mode 3 uses the V6 heap.
static void* MovieHeapAlloc(unsigned int size)
{
    if (g_MovieHeapKind == 3)
    {
        if (size <= g_MovieSbhThreshold)
        {
            MovieLock(9);
            void* block = nullptr;
            __try
            {
                block = MovieSbhAlloc(size);
            }
            __finally
            {
                MovieUnlock(9);
            }
            if (block != nullptr)
            {
                return block;
            }
        }
    }
    else if (g_MovieHeapKind == 2)
    {
        unsigned int rounded = 0x10;
        if (size != 0)
        {
            rounded = (size + 0x0F) & 0xFFFFFFF0;
        }
        if (rounded <= 0x1E0)
        {
            MovieLock(9);
            void* block = nullptr;
            __try
            {
                block = MovieOldSbhAlloc(rounded >> 4);
            }
            __finally
            {
                MovieUnlock(9);
            }
            if (block != nullptr)
            {
                return block;
            }
        }
        return HeapAlloc(g_MovieCrtHeap, 0, rounded);
    }

    size = MovieRoundHeapSize(size);
    return HeapAlloc(g_MovieCrtHeap, 0, size);
}

// FUN_06ad5414. calloc. Kind 3 and kind 2 are zeroed after the small-block alloc; the heap path uses flags 8.
static void* MovieCrtCalloc(unsigned int count, unsigned int size)
{
    unsigned int product = count * size;
    unsigned int ask = product;
    if (product <= 0xFFFFFFE0)
    {
        if (ask == 0)
        {
            ask = 1;
        }
        ask = (ask + 0x0F) & 0xFFFFFFF0;
    }
    for (;;)
    {
        void* block = nullptr;
        if (ask <= 0xFFFFFFE0)
        {
            if (g_MovieHeapKind == 3 && product <= g_MovieSbhThreshold)
            {
                MovieLock(9);
                __try
                {
                    block = MovieSbhAlloc(product);
                }
                __finally
                {
                    MovieUnlock(9);
                }
                if (block != nullptr)
                {
                    memset(block, 0, product);
                }
            }
            else if (g_MovieHeapKind == 2 && ask <= 0x1E0)
            {
                MovieLock(9);
                __try
                {
                    block = MovieOldSbhAlloc(ask >> 4);
                }
                __finally
                {
                    MovieUnlock(9);
                }
                if (block != nullptr)
                {
                    memset(block, 0, ask);
                }
            }
            if (block == nullptr)
            {
                block = HeapAlloc(g_MovieCrtHeap, 8, ask);
            }
        }
        if (block != nullptr || g_MovieNewMode == 0)
        {
            return block;
        }
        if (MovieCallNewHandler(ask) == 0)
        {
            return nullptr;
        }
    }
}

// 06ad0965 __nh_malloc. Does not throw.
static void* MovieNhMalloc(unsigned int size, int nhFlag)
{
    if (size > 0xFFFFFFE0)
    {
        return nullptr;
    }
    for (;;)
    {
        void* block = MovieHeapAlloc(size);
        if (block != nullptr || nhFlag == 0)
        {
            return block;
        }
        if (MovieCallNewHandler(size) == 0)
        {
            return nullptr;
        }
    }
}

// FUN_06ad07b3. Mode 1 is HeapFree. A null pointer returns.
static void MovieHeapFree(void* block)
{
    if (block == nullptr)
    {
        return;
    }
    if (g_MovieHeapKind == 3)
    {
        MovieLock(9);
        MovieSbhGroup* group = nullptr;
        __try
        {
            group = MovieSbhFind(block);
            if (group != nullptr)
            {
                MovieSbhFree(group, block);
            }
        }
        __finally
        {
            MovieUnlock(9);
        }
        if (group != nullptr)
        {
            return;
        }
    }
    else if (g_MovieHeapKind == 2)
    {
        MovieLock(9);
        uint8_t* header = nullptr;
        __try
        {
            MovieOldSbhDesc* desc = nullptr;
            uint8_t* page = nullptr;
            header = MovieOldSbhFind(block, &desc, &page);
            if (header != nullptr)
            {
                MovieOldSbhFree(desc, page, header);
            }
        }
        __finally
        {
            MovieUnlock(9);
        }
        if (header != nullptr)
        {
            return;
        }
    }
    HeapFree(g_MovieCrtHeap, 0, block);
}

struct MovieRuntimeErrorEntry
{
    uint32_t code;
    const char* text;
};

static const MovieRuntimeErrorEntry g_MovieRuntimeErrors[] = {
    { 0x02, "R6002\r\n- floating point not loaded\r\n" },
    { 0x08, "R6008\r\n- not enough space for arguments\r\n" },
    { 0x09, "R6009\r\n- not enough space for environment\r\n" },
    { 0x0A, "\r\nabnormal program termination\r\n" },
    { 0x10, "R6016\r\n- not enough space for thread data\r\n" },
    { 0x11, "R6017\r\n- unexpected multithread lock error\r\n" },
    { 0x12, "R6018\r\n- unexpected heap error\r\n" },
    { 0x13, "R6019\r\n- unable to open console device\r\n" },
    { 0x18, "R6024\r\n- not enough space for _onexit/atexit table\r\n" },
    { 0x19, "R6025\r\n- pure virtual function call\r\n" },
    { 0x1A, "R6026\r\n- not enough space for stdio initialization\r\n" },
    { 0x1B, "R6027\r\n- not enough space for lowio initialization\r\n" },
    { 0x1C, "R6028\r\n- unable to initialize heap\r\n" },
    { 0x78, "DOMAIN error\r\n" },
    { 0x79, "SING error\r\n" },
    { 0x7A, "TLOSS error\r\n" },
    { 0xFC, "\r\n" },
    { 0xFF, "runtime error " }
};

// FUN_06ad6790. Load user32 MessageBoxA / GetActiveWindow / GetLastActivePopup.
static int MovieRuntimeMessageBox(const char* text, const char* caption, unsigned int flags)
{
    static int (WINAPI* gMessageBoxA)(HWND, LPCSTR, LPCSTR, UINT) = nullptr;
    static HWND (WINAPI* gGetActiveWindow)() = nullptr;
    static HWND (WINAPI* gGetLastActivePopup)(HWND) = nullptr;
    if (gMessageBoxA == nullptr)
    {
        HMODULE user = LoadLibraryA("user32.dll");
        if (user == nullptr)
        {
            return 0;
        }
        gMessageBoxA = (int (WINAPI*)(HWND, LPCSTR, LPCSTR, UINT))GetProcAddress(user, "MessageBoxA");
        if (gMessageBoxA == nullptr)
        {
            return 0;
        }
        gGetActiveWindow = (HWND (WINAPI*)())GetProcAddress(user, "GetActiveWindow");
        gGetLastActivePopup = (HWND (WINAPI*)(HWND))GetProcAddress(user, "GetLastActivePopup");
    }
    HWND owner = nullptr;
    if (gGetActiveWindow != nullptr)
    {
        owner = gGetActiveWindow();
        if (owner != nullptr && gGetLastActivePopup != nullptr)
        {
            owner = gGetLastActivePopup(owner);
        }
    }
    return gMessageBoxA(owner, text, caption, flags);
}

// FUN_06ad2df1. MessageBox, or WriteFile when the error mode asks for the console.
static void MovieRuntimeError(unsigned int code)
{
    int count = (int)(sizeof(g_MovieRuntimeErrors) / sizeof(g_MovieRuntimeErrors[0]));
    int index = 0;
    while (index < count && g_MovieRuntimeErrors[index].code != code)
    {
        index = index + 1;
    }
    if (index >= count)
    {
        return;
    }
    const char* text = g_MovieRuntimeErrors[index].text;
    if (g_MovieErrorMode == 1 || (g_MovieErrorMode == 0 && g_MovieAppType == 1))
    {
        DWORD written = 0;
        HANDLE err = GetStdHandle((DWORD)-12);
        WriteFile(err, text, (DWORD)strlen(text), &written, nullptr);
        return;
    }
    if (code == 0xFC)
    {
        return;
    }
    char name[MAX_PATH];
    if (GetModuleFileNameA(nullptr, name, MAX_PATH) == 0)
    {
        strcpy(name, "<program name unknown>");
    }
    if (strlen(name) + 1 > 0x3Cu)
    {
        char* tail = name + strlen(name) - 0x3B;
        strncpy(tail, "...", 3);
    }
    char message[0xA4];
    strcpy(message, "Runtime Error!\n\nProgram: ");
    strcat(message, name);
    strcat(message, "\n\n");
    strcat(message, text);
    MovieRuntimeMessageBox(message, "Microsoft Visual C++ Runtime Library", 0x12010);
}

// FUN_06ad2db8. Extra report before the numbered message. Not taken while both
// mode globals stay 0.
static void MovieRuntimeErrorBanner()
{
    if (!(g_MovieErrorMode == 1 || (g_MovieErrorMode == 0 && g_MovieAppType == 1)))
        return;

    MovieRuntimeError(0xFC);
    if (g_MovieRuntimeHook != nullptr)
    {
        g_MovieRuntimeHook();
    }
    MovieRuntimeError(0xFF);
}

// 06ad532e. SetUnhandledExceptionFilter(saved).
static void MovieRestoreUnhandledFilter()
{
    SetUnhandledExceptionFilter(g_MovieSavedFilter);
}

// 06ad890c when DAT_06ae2440 <= 0: lock 2, unlock 2. The FILE walk is not taken.
static void MovieFlushStreams()
{
    MovieLock(2);
    if (g_MovieStreamCount > 0)
    {
        MovieUnlock(2);
        return;
    }
    MovieUnlock(2);
}

// 06ad5c72. Called from the slow exit range, not from __exit (param_2 != 0).
static void MovieCrtTermIo()
{
    MovieFlushStreams();
    if (g_MovieExitQuick == 0)
    {
        return;
    }
}

static void MovieCallInitterm(void (__cdecl** begin)(), void (__cdecl** end)())
{
    void (__cdecl** cursor)() = begin;
    while (cursor < end)
    {
        if (*cursor != nullptr)
        {
            (*cursor)();
        }
        cursor = cursor + 1;
    }
}

static void (__cdecl* g_MoviePreTerms[2])() = { nullptr, MovieCrtTermIo };
static void (__cdecl* g_MovieTerms[2])() = { nullptr, MovieRestoreUnhandledFilter };

// FUN_06ad14d5. __exit passes (code, 1, 0): skip the onexit walk, run the
// second terminator, ExitProcess.
static void MovieDoExit(unsigned int code, int skipOnexit, int quickFlag)
{
    MovieLockOnexit();
    if (g_MovieExitInProgress == 1)
    {
        TerminateProcess(GetCurrentProcess(), code);
    }
    g_MovieExitMarked = 1;
    g_MovieExitQuick = (uint8_t)quickFlag;
    if (skipOnexit == 0)
    {
        if (g_MovieOnexitBegin != nullptr)
        {
            void (__cdecl** cursor)() = g_MovieOnexitEnd - 1;
            if (cursor >= g_MovieOnexitBegin)
            {
                for (;;)
                {
                    if (*cursor != nullptr)
                    {
                        (*cursor)();
                    }
                    if (cursor <= g_MovieOnexitBegin)
                    {
                        break;
                    }
                    cursor = cursor - 1;
                }
            }
        }
        MovieCallInitterm(&g_MoviePreTerms[0], &g_MoviePreTerms[2]);
    }
    MovieCallInitterm(&g_MovieTerms[0], &g_MovieTerms[2]);
    if (quickFlag != 0)
    {
        MovieUnlockOnexit();
        return;
    }
    g_MovieExitInProgress = 1;
    ExitProcess(code);
}

// 06ad14b5 __exit.
static void MovieExit(int code)
{
    MovieDoExit((unsigned int)code, 1, 0);
}

struct MovieXcptAct
{
    uint32_t code;
    uint32_t signal;
    uint32_t handler;
};

static_assert(sizeof(MovieXcptAct) == 0xC, "FUN_06ad79e5 steps the table by 0xC");
static_assert(offsetof(MovieXcptAct, signal) == 4, "FUN_06ad79e5 compares [record+4] with the signal");

// DAT_06adfc80. Ten records, then the separate counts at 06adfcf8 / 06adfcfc / 06adfd04.
static MovieXcptAct g_MovieXcptAct[0x0A] = {
    {0xC0000005, 0x0Bu, 0},
    {0xC000001D, 0x04u, 0},
    {0xC0000096, 0x04u, 0},
    {0xC000008D, 0x08u, 0},
    {0xC000008E, 0x08u, 0},
    {0xC000008F, 0x08u, 0},
    {0xC0000090, 0x08u, 0},
    {0xC0000091, 0x08u, 0},
    {0xC0000092, 0x08u, 0},
    {0xC0000093, 0x08u, 0},
};
static int g_MovieFpeFirst = 3;
static int g_MovieFpeSpan = 7;
static int g_MovieXcptCount = 0x0A;
static void (__cdecl* g_MovieSigInt)(int) = nullptr;
static void (__cdecl* g_MovieSigBreak)(int) = nullptr;
static void (__cdecl* g_MovieSigAbrt)(int) = nullptr;
static void (__cdecl* g_MovieSigTerm)(int) = nullptr;

// The 0x74-byte per-thread block FUN_06ad1381 allocates: the VC6 CRT _tiddata. Only the
// members this module touches are named.
struct MovieThreadData
{
    uint32_t threadID;              // +0x00 _tid: GetCurrentThreadId
    uint32_t threadHandle;          // +0x04 _thandle: ORed with 0xFFFFFFFF on creation
    int errnoValue;                      // +0x08 _terrno (FUN_06ad24de)
    uint8_t Pad_0x0C[0x8];
    uint32_t holdRand;              // +0x14 _holdrand: 1 on creation (FUN_06ad136e)
    uint8_t Pad_0x18[0x38];
    MovieXcptAct* xcptActTab;      // +0x50 _pxcptacttab: g_MovieXcptAct (FUN_06ad136e), searched by _raise
    int xcptInfoPtrs;               // +0x54 _tpxcptinfoptrs: cleared and restored around a SIGILL/SIGFPE/SIGSEGV handler
    int fpeCode;                    // +0x58 _tfpecode: _raise(SIGFPE) sets 0x8C and passes it to the handler
    uint8_t Pad_0x5C[0x4];
    void (__cdecl* terminate)();    // +0x60 _terminate: called by FUN_06ad089c when set
    uint8_t Pad_0x64[0x10];
};

static_assert(offsetof(MovieThreadData, holdRand) == 0x14, "FUN_06ad136e stores 1 at ptd+0x14");
static_assert(offsetof(MovieThreadData, xcptActTab) == 0x50, "FUN_06ad136e stores the table at ptd+0x50");
static_assert(offsetof(MovieThreadData, fpeCode) == 0x58, "_raise (FUN_06ad7863) stores 0x8C at ptd+0x58");
static_assert(offsetof(MovieThreadData, terminate) == 0x60, "FUN_06ad089c reads ptd+0x60");
static_assert(sizeof(MovieThreadData) == 0x74, "calloc(1, 0x74) in FUN_06ad1381");

// FUN_06ad136e. The new per-thread block points at the exception-action table.
static void MovieInitPtd(MovieThreadData* ptd)
{
    ptd->xcptActTab = g_MovieXcptAct;
    ptd->holdRand = 1;
}

// FUN_06ad1381. TlsGetValue of DAT_06add570. A miss allocates 0x74 bytes and stores the thread id.
static MovieThreadData* MovieGetPtd()
{
    DWORD saved = GetLastError();
    MovieThreadData* ptd = (MovieThreadData*)TlsGetValue(g_MovieTlsIndex);
    if (ptd == nullptr)
    {
        ptd = (MovieThreadData*)MovieCrtCalloc(1, sizeof(MovieThreadData));
        if (ptd == nullptr || TlsSetValue(g_MovieTlsIndex, ptd) == 0)
        {
            MovieAmsgExit(0x10);
        }
        else
        {
            MovieInitPtd(ptd);
            ptd->threadHandle = ptd->threadHandle | 0xFFFFFFFF;
            ptd->threadID = GetCurrentThreadId();
        }
    }
    SetLastError(saved);
    return ptd;
}

// FUN_06ad12fc. TlsAlloc, then the first per-thread block. 0 if either step fails.
static int MovieInitThreadData()
{
    MovieInitStaticLocks();
    DWORD index = TlsAlloc();
    g_MovieTlsIndex = index;
    if (index == 0xFFFFFFFF)
    {
        return 0;
    }
    MovieThreadData* ptd = (MovieThreadData*)MovieCrtCalloc(1, sizeof(MovieThreadData));
    if (ptd == nullptr)
    {
        return 0;
    }
    if (TlsSetValue(g_MovieTlsIndex, ptd) == 0)
    {
        return 0;
    }
    MovieInitPtd(ptd);
    ptd->threadHandle = ptd->threadHandle | 0xFFFFFFFF;
    ptd->threadID = GetCurrentThreadId();
    return 1;
}

// FUN_06ad24de. errno lives at ptd + 8.
static int* MovieErrnoSlot()
{
    return &MovieGetPtd()->errnoValue;
}

// FUN_06ad79e5. 12-byte records; the signal number is at +4. A miss is 0.
static MovieXcptAct* MovieFindXcpt(int signal, MovieXcptAct* table)
{
    int count = g_MovieXcptCount;
    MovieXcptAct* end = table + count;
    MovieXcptAct* at = table;
    if (table->signal != (uint32_t)signal)
    {
        for (;;)
        {
            at = at + 1;
            if (at >= end)
            {
                break;
            }
            if (at->signal == (uint32_t)signal)
            {
                break;
            }
        }
    }
    if (at < end && at->signal == (uint32_t)signal)
    {
        return at;
    }
    return nullptr;
}

// FUN_06ad7863. _raise. 0x16 reads DAT_06ae1118. 0 is SIG_DFL and calls __exit(3). 1 is SIG_IGN.
static int MovieRaise(int signal)
{
    void (__cdecl* handler)(int) = nullptr;
    void (__cdecl** slot)(int) = nullptr;
    int locked = 0;
    MovieThreadData* ptd = nullptr;
    int sel = signal - SIGINT;
    if (sel == 0)
    {
        handler = g_MovieSigInt;
        slot = &g_MovieSigInt;
    }
    else
    {
        sel = signal - SIGILL;
        if (sel == 0 || signal == SIGFPE || signal == SIGSEGV)
        {
            ptd = MovieGetPtd();
            MovieXcptAct* found = MovieFindXcpt(signal, ptd->xcptActTab);
            slot = (void (__cdecl**)(int))&found->handler;
            handler = *slot;
        }
        else if (signal == SIGTERM)
        {
            handler = g_MovieSigTerm;
            slot = &g_MovieSigTerm;
        }
        else if (signal == SIGBREAK)
        {
            handler = g_MovieSigBreak;
            slot = &g_MovieSigBreak;
        }
        else if (signal == SIGABRT)
        {
            handler = g_MovieSigAbrt;
            slot = &g_MovieSigAbrt;
        }
        else
        {
            return -1;
        }
    }
    if (signal != SIGILL && signal != SIGFPE && signal != SIGSEGV)
    {
        locked = 1;
        MovieLock(1);
    }
    if (handler == SIG_IGN)
    {
        if (locked != 0)
        {
            MovieUnlock(1);
        }
        return 0;
    }
    if (handler == SIG_DFL)
    {
        if (locked != 0)
        {
            MovieUnlock(1);
        }
        MovieExit(3);
        return 0;
    }
    int savedXcptInfoPtrs = 0;
    int savedFpeCode = 0;
    int clearSlot = 1;
    if (signal == SIGILL || signal == SIGFPE || signal == SIGSEGV)
    {
        savedXcptInfoPtrs = ptd->xcptInfoPtrs;
        ptd->xcptInfoPtrs = 0;
        if (signal == SIGFPE)
        {
            savedFpeCode = ptd->fpeCode;
            ptd->fpeCode = _FPE_EXPLICITGEN;
            int offset = g_MovieFpeFirst * 12;
            int index = g_MovieFpeFirst;
            int limit = g_MovieFpeFirst + g_MovieFpeSpan;
            if (index < limit)
            {
                uint8_t* table = (uint8_t*)ptd->xcptActTab;
                do
                {
                    offset = offset + 0xC;
                    *(uint32_t*)(table + offset - 4) = 0;
                    index = index + 1;
                    limit = g_MovieFpeFirst + g_MovieFpeSpan;
                } while (index < limit);
            }
            clearSlot = 0;
        }
    }
    if (clearSlot != 0)
    {
        *slot = nullptr;
    }
    if (locked != 0)
    {
        MovieUnlock(1);
    }
    if (signal == SIGFPE)
    {
        typedef void (__cdecl* MovieFpeHandler)(int, int);
        MovieFpeHandler fpe = (MovieFpeHandler)handler;
        fpe(SIGFPE, ptd->fpeCode);
    }
    else
    {
        handler(signal);
    }
    if (signal == SIGFPE || signal == SIGSEGV || signal == SIGILL)
    {
        ptd->xcptInfoPtrs = savedXcptInfoPtrs;
        if (signal == SIGFPE)
        {
            ptd->fpeCode = savedFpeCode;
        }
    }
    return 0;
}

// FUN_06ad089c. SEH frame whose filter always handles; the level-0 handler
// jumps to FUN_06ad52a5.
static void MovieCppTerminate()
{
    __try
    {
        MovieThreadData* ptd = MovieGetPtd();
        if (ptd->terminate != nullptr)
        {
            __try
            {
                ptd = MovieGetPtd();
                void (__cdecl* hook)() = ptd->terminate;
                hook();
            }
            __except (1)
            {
            }
        }
    }
    __finally
    {
        MovieRuntimeError(0x0A);
        MovieRaise(0x16);
        MovieExit(3);
    }
}

// FUN_06ad5373. 1 when IsBadCodePtr says the pointer is code.
static int MovieFilterIsCode(void* pointer)
{
    if (IsBadCodePtr((FARPROC)pointer) != 0)
    {
        return 0;
    }
    return 1;
}

// FUN_06ad52d7. C++ exception 0xE06D7363 / 0x19930520 jumps to 06ad089c.
static LONG WINAPI MovieUnhandledFilter(EXCEPTION_POINTERS* pointers)
{
    EXCEPTION_RECORD* record = pointers->ExceptionRecord;
    if (record->ExceptionCode == 0xE06D7363
        && record->NumberParameters == 3
        && record->ExceptionInformation[0] == 0x19930520)
    {
        MovieCppTerminate();
        return 0;
    }
    if (g_MovieSavedFilter != nullptr && MovieFilterIsCode((void*)g_MovieSavedFilter) != 0)
    {
        return g_MovieSavedFilter(pointers);
    }
    return 0;
}

// LAB_06ad531d. Install the filter and keep whatever was there before.
// .CRT$XI initializers are int(*)() and a nonzero return aborts DLL load.
static int __cdecl MovieInstallExceptionFilter()
{
    g_MovieSavedFilter = SetUnhandledExceptionFilter(MovieUnhandledFilter);
    return 0;
}

// 06acff18 __amsg_exit.
static void MovieAmsgExit(int runtimeError)
{
    if (g_MovieErrorMode == 1 || (g_MovieErrorMode == 0 && g_MovieAppType == 1))
    {
        MovieRuntimeErrorBanner();
    }
    MovieRuntimeError((unsigned int)runtimeError);
    MovieExit(0xFF);
}

// LAB_06acf888. malloc(0x80). Failure is __amsg_exit(0x18).
// Deviation: returns 0 explicitly. Retail leaves the nonzero g_MovieOnexitEnd in
// EAX, which the UCRT would treat as a failed .CRT$XI initializer.
static int __cdecl MovieInitOnexitTable()
{
    MovieInitStaticLocks();
    if (g_MovieCrtHeap == nullptr)
    {
        MovieHeapInit(1);
    }
    void* block = MovieNhMalloc(0x80, 0);
    g_MovieOnexitBegin = (void (__cdecl**)())block;
    if (block == nullptr)
    {
        MovieAmsgExit(0x18);
    }
    g_MovieOnexitBegin[0] = nullptr;
    g_MovieOnexitEnd = g_MovieOnexitBegin;
    return 0;
}

#pragma section(".CRT$XIC", long, read)
extern "C" __declspec(allocate(".CRT$XIC")) int (__cdecl* g_MovieOnexitCrtInit)() = MovieInitOnexitTable;
#pragma comment(linker, "/include:_g_MovieOnexitCrtInit")

#pragma section(".CRT$XID", long, read)
extern "C" __declspec(allocate(".CRT$XID")) int (__cdecl* g_MovieFilterCrtInit)() = MovieInstallExceptionFilter;
#pragma comment(linker, "/include:_g_MovieFilterCrtInit")

static unsigned int MovieMsize(void* block)
{
    if (block == nullptr || g_MovieCrtHeap == nullptr)
    {
        return 0;
    }
    return (unsigned int)HeapSize(g_MovieCrtHeap, 0, block);
}

// FUN_06ad48e2. Grow or shrink a V6 block in place. 0 means the block was not resized.
static int MovieSbhResize(MovieSbhGroup* group, void* block, unsigned int size)
{
    uint8_t* header = group->header;
    unsigned int rounded = (size + 0x17) & 0xFFFFFFF0;
    int region = (int)(((uint8_t*)block - group->region) >> 15);
    int32_t* desc = (int32_t*)(header + region * 0x204 + 0x144);
    int32_t* front = (int32_t*)((uint8_t*)block - 4);
    uint32_t have = (uint32_t)*front - 1;
    uint32_t nextWord = *(uint32_t*)((uint8_t*)front + have);
    int32_t* nextBlock = (int32_t*)((uint8_t*)front + have);
    if ((int)have < (int)rounded)
    {
        if ((nextWord & 1) != 0 || (int)(nextWord + have) < (int)rounded)
        {
            return 0;
        }
        int classIndex = ((int)nextWord >> 4) - 1;
        if (classIndex > 0x3F)
        {
            classIndex = 0x3F;
        }
        if (nextBlock[1] == nextBlock[2])
        {
            MovieSbhClearBit(group, header, region, classIndex);
        }
        *(int32_t*)(nextBlock[2] + 4) = nextBlock[1];
        *(int32_t*)(nextBlock[1] + 8) = nextBlock[2];
        int remain = (int)(nextWord + have - rounded);
        if (remain > 0)
        {
            int newIndex = (remain >> 4) - 1;
            int32_t* piece = (int32_t*)((uint8_t*)block - 4 + rounded);
            if (newIndex > 0x3F)
            {
                newIndex = 0x3F;
            }
            int32_t* head = desc + newIndex * 2;
            piece[1] = head[1];
            piece[2] = (int32_t)head;
            head[1] = (int32_t)piece;
            *(int32_t*)(piece[1] + 8) = (int32_t)piece;
            if (piece[1] == piece[2])
            {
                MovieSbhSetBit(group, header, region, newIndex);
            }
            *piece = remain;
            *(int32_t*)((uint8_t*)piece + remain - 4) = remain;
        }
        *(uint32_t*)((uint8_t*)block - 4) = rounded + 1;
        *(uint32_t*)((uint8_t*)block + rounded - 8) = rounded + 1;
    }
    else if ((int)rounded < (int)have)
    {
        int remain = (int)have - (int)rounded;
        *(uint32_t*)((uint8_t*)block - 4) = rounded + 1;
        int32_t* piece = (int32_t*)((uint8_t*)block - 4 + rounded);
        int newIndex = (remain >> 4) - 1;
        *(uint32_t*)((uint8_t*)piece - 4) = rounded + 1;
        if (newIndex > 0x3F)
        {
            newIndex = 0x3F;
        }
        if ((nextWord & 1) == 0)
        {
            int nextIndex = ((int)nextWord >> 4) - 1;
            if (nextIndex > 0x3F)
            {
                nextIndex = 0x3F;
            }
            if (nextBlock[1] == nextBlock[2])
            {
                MovieSbhClearBit(group, header, region, nextIndex);
            }
            *(int32_t*)(nextBlock[2] + 4) = nextBlock[1];
            *(int32_t*)(nextBlock[1] + 8) = nextBlock[2];
            remain = remain + (int)nextWord;
            newIndex = (remain >> 4) - 1;
            if (newIndex > 0x3F)
            {
                newIndex = 0x3F;
            }
        }
        int32_t* head = desc + newIndex * 2;
        piece[1] = head[1];
        piece[2] = (int32_t)head;
        head[1] = (int32_t)piece;
        *(int32_t*)(piece[1] + 8) = (int32_t)piece;
        if (piece[1] == piece[2])
        {
            MovieSbhSetBit(group, header, region, newIndex);
        }
        *piece = remain;
        *(int32_t*)((uint8_t*)piece + remain - 4) = remain;
    }
    return 1;
}

// FUN_06ad51fc. Shrink or grow an old-heap block inside its page. 0 means allocate a new one.
static int MovieOldSbhResize(MovieOldSbhDesc* desc, uint8_t* page, uint8_t* header, unsigned int classValue)
{
    unsigned int have = *header;
    uint32_t* pair = (uint32_t*)((uint8_t*)desc + 0x18) + (((page - desc->region) >> 12) * 2);
    if (classValue < have)
    {
        *header = (uint8_t)classValue;
        pair[0] = pair[0] + (have - classValue);
        pair[1] = 0xF1;
        return 1;
    }
    if (classValue <= have)
    {
        return 0;
    }
    uint8_t* end = header + classValue;
    if (page + 0xF8 < end)
    {
        return 0;
    }
    uint8_t* scan = header + have;
    while (scan < end && *scan == 0)
    {
        scan = scan + 1;
    }
    if (scan != end)
    {
        return 0;
    }
    *header = (uint8_t)classValue;
    if (header <= *(uint8_t**)page && *(uint8_t**)page < end)
    {
        if (end < page + 0xF8)
        {
            int gap = 0;
            *(uint8_t**)page = end;
            while (end[gap] == 0)
            {
                gap = gap + 1;
            }
            *(uint32_t*)(page + 4) = (uint32_t)gap;
        }
        else
        {
            *(uint32_t*)(page + 4) = 0;
            *(uint8_t**)page = page + 8;
        }
    }
    pair[0] = pair[0] + (have - classValue);
    return 1;
}

static unsigned int MovieHeapCopyLength(void* block, unsigned int size, int oldKind)
{
    unsigned int have = 0;
    if (oldKind == 3)
    {
        have = *(uint32_t*)((uint8_t*)block - 4) - 1;
    }
    else
    {
        have = (unsigned int)(*(uint8_t*)block) << 4;
    }
    if (have > size)
    {
        have = size;
    }
    return have;
}

// FUN_06ad15a6. _realloc. Kind 1 is HeapReAlloc with flags 0 after the 16-byte round.
static void* MovieHeapRealloc(void* block, unsigned int size)
{
    if (block == nullptr)
    {
        return MovieNhMalloc(size, g_MovieNewMode);
    }
    if (size == 0)
    {
        MovieHeapFree(block);
        return nullptr;
    }
    void* result = nullptr;
    for (;;)
    {
        result = nullptr;
        if (g_MovieHeapKind == 3)
        {
            if (size <= 0xFFFFFFE0)
            {
                MovieLock(9);
                MovieSbhGroup* group = nullptr;
                __try
                {
                    group = MovieSbhFind(block);
                    if (group != nullptr)
                    {
                        if (size <= g_MovieSbhThreshold)
                        {
                            if (MovieSbhResize(group, block, size) == 0)
                            {
                                result = MovieSbhAlloc(size);
                                if (result != nullptr)
                                {
                                    unsigned int copy = MovieHeapCopyLength(block, size, 3);
                                    memmove(result, block, copy);
                                    group = MovieSbhFind(block);
                                    MovieSbhFree(group, block);
                                }
                            }
                            else
                            {
                                result = block;
                            }
                        }
                        if (result == nullptr)
                        {
                            unsigned int rounded = size;
                            if (rounded == 0)
                            {
                                rounded = 1;
                            }
                            rounded = (rounded + 0x0F) & 0xFFFFFFF0;
                            result = HeapAlloc(g_MovieCrtHeap, 0, rounded);
                            if (result != nullptr)
                            {
                                unsigned int copy = MovieHeapCopyLength(block, rounded, 3);
                                memmove(result, block, copy);
                                MovieSbhFree(group, block);
                            }
                        }
                    }
                }
                __finally
                {
                    MovieUnlock(9);
                }
                if (group == nullptr)
                {
                    unsigned int rounded = size;
                    if (rounded == 0)
                    {
                        rounded = 1;
                    }
                    rounded = (rounded + 0x0F) & 0xFFFFFFF0;
                    size = rounded;
                    result = HeapReAlloc(g_MovieCrtHeap, 0, block, rounded);
                }
            }
        }
        else if (g_MovieHeapKind == 2)
        {
            unsigned int rounded = size;
            if (size <= 0xFFFFFFE0)
            {
                if (size == 0)
                {
                    rounded = 0x10;
                }
                else
                {
                    rounded = (size + 0x0F) & 0xFFFFFFF0;
                }
                size = rounded;
            }
            if (rounded <= 0xFFFFFFE0)
            {
                MovieLock(9);
                MovieOldSbhDesc* desc = nullptr;
                uint8_t* page = nullptr;
                uint8_t* header = nullptr;
                __try
                {
                    header = MovieOldSbhFind(block, &desc, &page);
                    if (header == nullptr)
                    {
                        result = HeapReAlloc(g_MovieCrtHeap, 0, block, rounded);
                    }
                    else
                    {
                        if (rounded < 0x1E0)
                        {
                            unsigned int classValue = rounded >> 4;
                            if (MovieOldSbhResize(desc, page, header, classValue) == 0)
                            {
                                result = MovieOldSbhAlloc(classValue);
                                if (result != nullptr)
                                {
                                    unsigned int copy = (unsigned int)(*header) << 4;
                                    if (copy > rounded)
                                    {
                                        copy = rounded;
                                    }
                                    memmove(result, block, copy);
                                    MovieOldSbhFree(desc, page, header);
                                }
                            }
                            else
                            {
                                result = block;
                            }
                        }
                        if (result == nullptr)
                        {
                            result = HeapAlloc(g_MovieCrtHeap, 0, rounded);
                            if (result != nullptr)
                            {
                                unsigned int copy = (unsigned int)(*header) << 4;
                                if (copy > rounded)
                                {
                                    copy = rounded;
                                }
                                memmove(result, block, copy);
                                MovieOldSbhFree(desc, page, header);
                            }
                        }
                    }
                }
                __finally
                {
                    MovieUnlock(9);
                }
            }
        }
        else
        {
            if (size <= 0xFFFFFFE0)
            {
                if (size == 0)
                {
                    size = 1;
                }
                size = (size + 0x0F) & 0xFFFFFFF0;
                result = HeapReAlloc(g_MovieCrtHeap, 0, block, size);
            }
        }
        if (result != nullptr || g_MovieNewMode == 0)
        {
            return result;
        }
        if (MovieCallNewHandler(size) == 0)
        {
            return nullptr;
        }
    }
}

// FUN_06acf7f8. Lock 0xD around the table update.
static void (__cdecl* MovieOnexitRegister(void (__cdecl* callback)()))()
{
    MovieLockOnexit();
    unsigned int have = MovieMsize(g_MovieOnexitBegin);
    unsigned int used = (unsigned int)((unsigned char*)g_MovieOnexitEnd - (unsigned char*)g_MovieOnexitBegin);
    unsigned int need = used + 4;
    void (__cdecl** slot)() = g_MovieOnexitEnd;
    void (__cdecl* result)() = callback;
    if (have < need)
    {
        unsigned int newBytes = MovieMsize(g_MovieOnexitBegin) + 0x10;
        void (__cdecl** grown)() = (void (__cdecl**)())MovieHeapRealloc(g_MovieOnexitBegin, newBytes);
        if (grown == nullptr)
        {
            result = nullptr;
        }
        else
        {
            int delta = (int)((unsigned char*)g_MovieOnexitEnd - (unsigned char*)g_MovieOnexitBegin);
            g_MovieOnexitBegin = grown;
            slot = (void (__cdecl**)())((unsigned char*)grown + (((unsigned int)delta >> 2) * 4));
            g_MovieOnexitEnd = slot;
        }
    }
    if (result != nullptr)
    {
        *slot = callback;
        g_MovieOnexitEnd = slot + 1;
        result = callback;
    }
    MovieUnlockOnexit();
    return result;
}

// FUN_06acf3d0. operator delete -> free (FUN_06ad07b3).
void __cdecl MovieOperatorDelete(void* block)
{
    MovieHeapFree(block);
}

// 0x06acf3db. operator new -> __nh_malloc(size, 1).
void* __cdecl MovieOperatorNew(unsigned int size)
{
    return MovieNhMalloc(size, 1);
}

// FUN_06ad970e. Throw of length_error("string too long"). No in-DLL typed catch.
void __cdecl MovieThrowStringTooLong()
{
    throw std::length_error("string too long");
}

// FUN_06acf876. Registers through FUN_06acf7f8; 0 on success, -1 on failure.
int __cdecl MovieRegisterAtexit(void (__cdecl* callback)())
{
    void (__cdecl* stored)() = MovieOnexitRegister(callback);
    return (stored != nullptr) - 1;
}

// LAB_06acf7ef. __amsg_exit(0x19); does not return.
void __cdecl MovieAbortRuntime()
{
    MovieAmsgExit(0x19);
}

// FUN_06acfda2. PROCESS_ATTACH calls FUN_06ad12fc. A zero result calls FUN_06ad2d0a and returns 0.
BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID Reserved)
{
    (void)module;
    (void)Reserved;
    if (reason == DLL_PROCESS_ATTACH)
    {
        if (MovieInitThreadData() == 0)
        {
            MovieHeapShutdown();
            return FALSE;
        }
    }
    return TRUE;
}
