// Character classification and locale conversion of the runtime: the ctype words,
// LCMapString, toupper and strtol.
//
// Retail: movie.dll, the statically linked C runtime.

#include "RuntimeInternal.h"

#include <malloc.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    int g_MovieMbCodePage = 1;
    int g_MovieLocaleUseOs = 0;
    LONG g_MovieLocaleRefs = 0;
    int g_MovieLocaleOwned = 0;

    // Word at DAT_06add75a + byte*2. PTR_DAT_06add750 holds 06add75a.
    // 0x20 is 0x48, 0x09..0x0D are 0x28, 0x00..0x1F and 0x7F are 0x20, '0'..'9' are 0x84.
    // 'A'..'F' are 0x81, 'G'..'Z' are 0x01, 'a'..'f' are 0x82, 'g'..'z' are 0x02.
    // 0x80..0xFF are 0. The other bytes below 0x80 are 0x10.
    uint16_t MovieCtypeWord(unsigned int byte)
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
    unsigned int MovieCtypeMask(unsigned int byte, unsigned int mask)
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
    int g_MovieLcMapKind = 0;
    unsigned int g_MovieLcCodePage = 0;

    // Stop at a zero or after Count bytes. A zero returns the offset; otherwise Count.
    // Retail: 0x06ad7d8f
    int MovieLcMapBound(const char* text, int count)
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
    int MovieLcMapString(unsigned int locale, unsigned int flags, const char* source, int sourceCount, char* dest, int destCount, unsigned int codePage, int multiFlag)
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

    // C locale is ASCII. Otherwise a lower-case ctype bit reaches LCMapString.
    // Retail: 0x06ad8c00
    unsigned int MovieCrtToUpperOs(unsigned int byte)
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
    unsigned int MovieCrtToUpper(unsigned int byte)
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
} // namespace

// FUN_06ad641e / FUN_06ad6435. The fourth argument pushed by 06ad641e is 0.
int MovieCrtStrtol(const char* text, char** end, int base)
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
