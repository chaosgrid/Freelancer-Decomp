// IDS string lookup: the list of registered resource DLLs and the STRINGTABLE and raw-resource
// string loading.
//
// The functions are declared and described in IDsStrings.h.
//
// Retail: freelancer.exe, the IDS string helpers.

#include "IDsStrings.h"
#include "Port/MsvcrtCompat.h" // MsvcrtWtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "DACOM/DACOM.h"
#include "Common/MiscUtil.h" // FormatGroupedNumber (FUN_004779a0)
#include "Resources/StringIDs.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <vector>

// Helpers local to this file.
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
} // namespace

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
