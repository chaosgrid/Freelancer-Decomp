// IDS string lookup: the list of registered resource DLLs, STRINGTABLE and raw-resource string
// loading, and the helpers that append and format IDS text.
//
// The functions are declared and described in ids_strings.h.
//
// Retail: freelancer.exe, the IDS string helpers.

#include "Common/Fonts/ids_strings.h"
#include "Port/MsvcrtCompat.h" // MsvcrtWtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "Common/Text.h"
#include "DACOM/DACOM.h"
#include "Core/globals.h"
#include "Common/misc_util.h" // FormatGroupedNumber (FUN_004779a0)
#include "Resources/StringIDs.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <vector>

namespace
{
    // DAT_0067c3fc (the allocator byte) / DAT_0067c400..DAT_0067c408: the ids resource DLLs,
    // a std::vector<HMODULE>. LAB_0057d7b0 (static init) zeroes it and registers LAB_0057d7e0,
    // which frees the buffer, through atexit. An ids value's high word indexes it.
    std::vector<HMODULE> g_IDsModules;

    // FUN_0057d980, cdecl(&ids): the module the high word of *Ids names. In range the high word
    // is cleared and the element returned -- a registered null handle included; otherwise null
    // and *Ids untouched.
    HMODULE TakeIDsModule(unsigned int* ids)
    {
        unsigned int const index = *ids >> 16;
        if (index >= g_IDsModules.size())
            return nullptr;
        *ids &= 0xffff;
        return g_IDsModules[index];
    }

    // FUN_0057d9c0, cdecl(module, id, &data, &words): the resource of type 0x17 named by the
    // numeric id.
    bool LoadRawTextResource(HMODULE module, unsigned int id, wchar_t const** outData,
                              unsigned int* outWordCount)
    {
        *outData = nullptr;
        *outWordCount = 0;

        HRSRC resourceInfo = FindResourceExA(module, MAKEINTRESOURCEA(0x17), MAKEINTRESOURCEA(id), 0);
        if (resourceInfo == nullptr)
            return false;

        DWORD sizeBytes = SizeofResource(module, resourceInfo);
        HGLOBAL resourceData = LoadResource(module, resourceInfo);
        if (resourceData == nullptr)
            return false;

        LPVOID data = LockResource(resourceData);
        if (data == nullptr)
            return false;

        *outWordCount = sizeBytes >> 1;
        *outData = static_cast<wchar_t const*>(data);
        return true;
    }
}

unsigned int RegisterIDsResourceModule(HMODULE module)
{
    // FUN_0057d800, cdecl(module): returns the ids base of this DLL. No null test and no
    // duplicate test.
    unsigned int const base = (unsigned int)g_IDsModules.size() << 16;
    g_IDsModules.push_back(module);
    return base;
}

HMODULE GetIDsResourceModule(unsigned int ids)
{
    return TakeIDsModule(&ids);
}

unsigned int GetIDsStringW(unsigned int ids, wchar_t* dest, int destChars)
{
    // FUN_00434720, cdecl(unused, ids, dest, count); the first
    // argument is never read. FUN_0057d980 runs on the ids copy first, so the block and entry
    // below come from the low word only when the high word named a registered module; a null
    // module (out of range, or a registered null handle) goes to FindResourceExA as is, which
    // searches the process image.
    HMODULE const module = TakeIDsModule(&ids);
    if (dest != nullptr && destChars < 1)
        return 0;

    // The block is a WORD.
    unsigned short const block = (unsigned short)((ids >> 4) + 1);
    unsigned int entry = ids & 0xf;
    HRSRC const resourceInfo =
        FindResourceExA(module, MAKEINTRESOURCEA(6), MAKEINTRESOURCEA(block), 0);
    unsigned short const* cursor = nullptr;
    if (resourceInfo != nullptr)
        cursor = static_cast<unsigned short const*>(
            LockResource(LoadResource(module, resourceInfo)));
    if (cursor == nullptr)
    {
        if (dest != nullptr)
            dest[0] = L'\0';
        return 0;
    }

    while (entry != 0)
    {
        --entry;
        cursor = cursor + cursor[0] + 1;
    }

    unsigned int const length = cursor[0];
    if (dest == nullptr)
        return length;

    // Unsigned min.
    unsigned int count = (unsigned int)(destChars - 1);
    if (!(count < length))
        count = length;
    wcsncpy(dest, reinterpret_cast<wchar_t const*>(cursor + 1), count);
    dest[count] = L'\0';
    return count;
}

unsigned int GetIDsStringWWithRawFallback(unsigned int ids, wchar_t* dest, int destChars)
{
    // FUN_004347e0, cdecl(unused, ids, dest, count). Only a zero STRINGTABLE result falls back to
    // the raw resource.
    unsigned int const copied = GetIDsStringW(ids, dest, destChars);
    if (copied != 0)
        return copied;

    // Retail's room is DestChars - 1 taken unsigned (004347e0), so a destination of no
    // characters receives the whole raw resource. The port copies nothing then, as
    // GetIDsStringW does.
    if (destChars < 1)
        return 0;

    // The module is not tested (a null one searches the process image).
    HMODULE const module = TakeIDsModule(&ids);
    wchar_t const* rawData = nullptr;
    unsigned int rawWordCount = 0;
    if (!LoadRawTextResource(module, ids & 0xffff, &rawData, &rawWordCount))
        return 0;

    // Unsigned min; the text starts one word into the resource. Dest is written without a null
    // test.
    unsigned int count = rawWordCount - 1;
    unsigned int const room = (unsigned int)(destChars - 1);
    if (!(count < room))
        count = room;
    memcpy(dest, rawData + 1, count * sizeof(wchar_t));
    dest[count] = L'\0';
    return count;
}

FmtStr::Val const* FmtStrFindValue(FmtStr const* fmt, unsigned char index, unsigned short tag)
{
    // Retail FUN_004ba830 (NN_StoryStar.cpp, cdecl): the first Val of Fmt's list whose TypeTag
    // (+0x08) equals Tag and whose Flags byte (+0x0a) equals Index; null when none does.
    for (FmtStr::Val const* node = fmt->m_Head; node != nullptr; node = node->m_Next)
    {
        if (node->m_TypeTag == tag && node->m_Flags == index)
            return node;
    }
    return nullptr;
}

namespace
{
    // The escape switch's "Override" term for 'I' and 'L'.
    inline unsigned int PositiveOverride(int override)
    {
        return override > 0 ? (unsigned int)override : 0;
    }
}

int FormatFmtStrMadLib(FmtStr const* fmt, wchar_t* dest, int destChars, bool includeMission)
{
    // Retail FUN_004ba860 (NN_StoryStar.cpp, cdecl, 0x20dc-byte frame). Fmt->MadLibId names an
    // ids string that is the TEMPLATE; its '%' escapes are expanded against Fmt's Val list.
    // Every ids load below is FUN_004347e0 into the cursor with the room left, the FDUMP
    // "Failed to load ids" at line 0x2b3 on a zero result, and the end-of-buffer rewrite --
    // FUN_004bb140's body (AppendIDsStringOrWarn), written out inline at most sites.
    wchar_t* const end = dest + destChars;
    if (fmt->m_MadLibID == 0)
    {
        *dest = L'\0';
        return 0;
    }

    // The result is not tested.
    wchar_t templateObject[0x1000];
    GetIDsStringWWithRawFallback(fmt->m_MadLibID, templateObject, 0x1000);

    wchar_t* cursor = dest;
    wchar_t const* src = templateObject;
    bool escape = false;
    wchar_t ch = *src;
    while (ch != L'\0')
    {
        ++src;
        if (ch == L'%')
        {
            // The next character is an escape code; "%%" sets the flag again.
            escape = true;
            ch = *src;
            continue;
        }
        if (!escape)
        {
            // A literal, re-terminated after every character. Retail stores it with no room test
            // (004bb05d); the port drops a literal that would leave no room for the terminator.
            if (cursor + 1 < end)
            {
                *cursor = ch;
                ++cursor;
                *cursor = L'\0';
            }
            ch = *src;
            continue;
        }

        // Up to 64 decimal digits after the code, _wtoi'd into the byte index.
        wchar_t digits[0x41];
        int digitCount = 0;
        while (*src >= L'0' && *src <= L'9' && digitCount < 0x40)
        {
            digits[digitCount] = *src;
            ++src;
            ++digitCount;
        }
        digits[digitCount] = L'\0';
        unsigned char const index = (unsigned char)MsvcrtWtoi(digits);

        // "v<digit>" -- the digit is the LOW BYTE of the next wchar, compared signed.
        int override = -1;
        if (*src == L'v')
        {
            signed char const next = (signed char)(src[1] & 0xff);
            if (next >= '0' && next <= '9')
            {
                override = next - '0';
                src += 2;
            }
        }

        // Switch byte table 0x004bb0ec.
        FmtStr::Val const* found = nullptr;
        switch (ch)
        {
        case L'!':
            // The nested FmtStr into the rest of the buffer with the same flag.
            found = FmtStrFindValue(fmt, index, L'!');
            if (found != nullptr)
            {
                cursor += FormatFmtStrMadLib(found->subtree, cursor,
                                             (int)(end - cursor), includeMission);
            }
            break;

        case L'M':
            // Only with the flag, then the generic path below.
            if (!includeMission)
                break;
            // fall through
        case L'B':
        case L'G':
        case L'R':
        case L'S':
        case L's':
            // The value's ids, skipped when it is 2.
            found = FmtStrFindValue(fmt, index, (unsigned short)ch);
            if (found != nullptr && found->value != 2)
                AppendIDsStringOrWarn(&cursor, end, found->value);
            break;

        case L'F':
            // With an override, the faction's Override-th alternative name.
            found = FmtStrFindValue(fmt, index, L'F');
            if (found != nullptr)
            {
                if (override < 0)
                    AppendIDsStringOrWarn(&cursor, end, found->value);
                else
                    AppendIDsStringOrWarn(&cursor, end,
                                          found->value + override * 0x64 + 0x202fa);
            }
            break;

        case L'd':
            // FUN_004779a0.
            found = FmtStrFindValue(fmt, index, L'd');
            if (found != nullptr)
            {
                wchar_t number[0x20];
                FormatGroupedNumber(number, (int)found->value, 0x1f);
                size_t const length = wcslen(number);
                if (cursor + length < end)
                {
                    wcscat(cursor, number);
                    cursor += length;
                }
            }
            break;

        case L'Z':
            // A zone id below 0x40 is a sector -- "sector" (0x331b), a space (ids 1), the column
            // letter and the row digit; anything else is the zone's own ids.
            found = FmtStrFindValue(fmt, index, L'Z');
            if (found != nullptr)
            {
                unsigned int const zone = found->value;
                if (override < 0)
                {
                    if (zone >= 0x40)
                    {
                        AppendIDsStringOrWarn(&cursor, end, zone);
                    }
                    else
                    {
                        AppendIDsStringOrWarn(&cursor, end, IDS_SECTOR_PREFIX);
                        AppendIDsStringOrWarn(&cursor, end, IDS_BLANK);
                        AppendIDsStringOrWarn(&cursor, end, (zone & 7) + 0x514);
                        AppendIDsStringOrWarn(&cursor, end, ((zone >> 3) & 7) + 0x506);
                    }
                }
                else
                {
                    if (zone >= 0x40)
                    {
                        AppendIDsStringOrWarn(&cursor, end, zone + override * 0xc8 + 0x11349);
                    }
                    else
                    {
                        AppendIDsStringOrWarn(&cursor, end, override * 0xc8 + 0x50fa0);
                        AppendIDsStringOrWarn(&cursor, end, IDS_BLANK);
                        AppendIDsStringOrWarn(&cursor, end, (zone & 7) + 0x514);
                        AppendIDsStringOrWarn(&cursor, end, ((zone >> 3) & 7) + 0x506);
                    }
                }
            }
            break;

        case L'I':
            found = FmtStrFindValue(fmt, index, L'I');
            if (found != nullptr)
            {
                AppendIDsStringOrWarn(&cursor, end,
                                      found->value + PositiveOverride(override) * 0x64 +
                                          0x507d0);
            }
            break;

        case L'L':
            found = FmtStrFindValue(fmt, index, L'L');
            if (found != nullptr)
            {
                AppendIDsStringOrWarn(&cursor, end,
                                      found->value + PositiveOverride(override) * 0x64 +
                                          0x50bb8);
            }
            break;

        default:
            // Every other code emits nothing.
            break;
        }

        escape = false;
        ch = *src;
    }
    if (cursor == end)
    {
        --cursor;
        *cursor = L'\0';
    }
    return (int)(cursor - dest);
}

void AppendIDsStringOrWarn(wchar_t** inOutCursor, wchar_t* end, unsigned int ids)
{
    // Retail FUN_004bb140 (cdecl).
    wchar_t* cursor = *inOutCursor;
    unsigned int remainingChars = (unsigned int)(end - cursor);
    unsigned int copied = GetIDsStringWWithRawFallback(ids, cursor, (int)remainingChars);
    if (copied == 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to load ids: %u",
              "E:\\FL\\Scratch\\Source\\Client\\nn\\NN_StoryStar.cpp", 0x2b3, ids);
    }
    cursor += copied;
    if (cursor == end)
    {
        // Buffer completely filled: retail rewinds one wchar, zero-terminates it, then restores
        // the cursor to pEnd so the caller still sees the buffer as "full".
        cursor -= 1;
        *cursor = L'\0';
        cursor += 1;
    }
    *inOutCursor = cursor;
}
