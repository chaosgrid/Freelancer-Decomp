// String copies, code page conversions, GUID strings, number parsing, the 64-character coding
// and the case-insensitive compare of names.
//
// Retail: gundll.dll, string helpers (0x10001d90..0x1000287f), GunStrICmp (0x10037bf0).

#include "Text.h"

#include "GunMemory.h"
#include "GunDll/Protocol.h"

#include <string.h>
#include <wchar.h>

// Retail: 0x10001d90
char* GunStrDupA(const char* text)
{
    if (text == nullptr)
        return nullptr;
    char* const copy = static_cast<char*>(GunAlloc(strlen(text) + 1));
    if (copy == nullptr)
        return nullptr;
    char* out = copy;
    char character;
    do
    {
        character = *text++;
        *out++ = character;
    } while (character != '\0');
    return copy;
}

// Retail: 0x10001dd0
wchar_t* GunStrDupW(const wchar_t* text)
{
    if (text == nullptr)
        return nullptr;
    wchar_t* const copy = static_cast<wchar_t*>(GunAlloc(wcslen(text) * 2 + 2));
    if (copy == nullptr)
        return nullptr;
    wcscpy(copy, text);
    return copy;
}

// Characters without an ANSI form are replaced by 'X' and reported.
// Retail: 0x10001e10
HRESULT GunWideToAnsi(const wchar_t* text, char* buffer, int size, int* length)
{
    char defaultValue = 'X';
    BOOL usedDefault = FALSE;
    const int written = WideCharToMultiByte(CP_ACP, 0, text, -1, buffer, size, &defaultValue, &usedDefault);
    if (written == 0)
        return HRESULT_FROM_WIN32(GetLastError());
    if (usedDefault != FALSE)
        return GUN_E_UNCONVERTIBLE;
    if (length != nullptr)
        *length = written;
    return S_OK;
}

// 0x10001f90. The XML reader uses it to compare element names as ANSI (0x1001cd10, 0x1001cec0).
HRESULT GunNarrowInPlace(wchar_t* text, unsigned long length, unsigned long* narrowLength)
{
    unsigned long written = 0;
    char narrow[0x80];
    if (text == nullptr)
        return S_OK;
    if (length + 1 >= 0x80)
        return GUN_E_STRINGTOOLONG;
    const HRESULT result = GunWideToAnsi(text, narrow, sizeof(narrow), reinterpret_cast<int*>(&written));
    if (result >= 0)
    {
        memcpy(text, narrow, written);
        *narrowLength = written;
    }
    return result;
}

// 0x10002020. The last error is read twice, as the original does (0x1000204c, 0x1000205c).
HRESULT GunWideToUTF8(const wchar_t* text, char* buffer, int size, int* length)
{
    const int written = WideCharToMultiByte(CP_UTF8, 0, text, -1, buffer, size, nullptr, nullptr);
    if (written == 0)
    {
        if (GetLastError() == ERROR_INSUFFICIENT_BUFFER)
            return GUN_E_BUFFERTOOSMALL;
        return HRESULT_FROM_WIN32(GetLastError());
    }
    *length = written;
    return S_OK;
}

// Retail: 0x10002080
HRESULT GunWideToUTF8Alloc(const wchar_t* text, char** utf8, int* length)
{
    int written = 0;
    if (text == nullptr)
        return S_OK;
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    char* const buffer = static_cast<char*>(GunAlloc(size));
    if (buffer == nullptr)
        return E_OUTOFMEMORY;
    const HRESULT result = GunWideToUTF8(text, buffer, size, &written);
    if (result < 0)
    {
        GunFree(buffer);
        return result;
    }
    *utf8 = buffer;
    if (length != nullptr)
        *length = written;
    return result;
}

// 0x100021d0. The receive path passes the byte count of the text as Capacity (0x10008e60).
HRESULT GunUTF8ToWide(const char* text, int capacity, wchar_t** wide)
{
    if (text == nullptr)
        return S_OK;
    wchar_t* const buffer = static_cast<wchar_t*>(GunAlloc(capacity * 2));
    if (buffer == nullptr)
        return E_OUTOFMEMORY;
    if (MultiByteToWideChar(CP_UTF8, 0, text, -1, buffer, capacity) != 0)
    {
        *wide = buffer;
        return S_OK;
    }
    const HRESULT result = HRESULT_FROM_WIN32(GetLastError());
    GunFree(buffer);
    return result;
}

// 0x10002260. Used only by DllUnregisterServer (0x10001030).
HRESULT GunGUIDToAnsiAlloc(const GUID* guid, char** text)
{
    char ansi[40];
    wchar_t wide[40];
    if (StringFromGUID2(*guid, wide, 40) == 0)
        return HRESULT_FROM_WIN32(GetLastError());
    if (WideCharToMultiByte(CP_ACP, 0, wide, -1, ansi, 40, nullptr, nullptr) == 0)
        return HRESULT_FROM_WIN32(GetLastError());
    char* const copy = GunStrDupA(ansi);
    *text = copy;
    return copy != nullptr ? S_OK : E_OUTOFMEMORY;
}

// Retail: 0x10002300
HRESULT GunGUIDToWideAlloc(const GUID* guid, wchar_t** text)
{
    wchar_t wide[40];
    if (StringFromGUID2(*guid, wide, 40) == 0)
        return HRESULT_FROM_WIN32(GetLastError());
    wchar_t* const copy = GunStrDupW(wide);
    *text = copy;
    return copy != nullptr ? S_OK : E_OUTOFMEMORY;
}

// A '-' may stand anywhere, once; it makes the result negative and, like every
// character, multiplies the value by ten and adds the last digit again ("1-2" is -112). The value
// wraps around on overflow.
// Retail: 0x10002480
HRESULT GunParseDecimalW(const wchar_t* text, int* value)
{
    wchar_t character = *text;
    unsigned long accumulated = 0;
    unsigned long digit = 0;
    bool negative = false;
    if (character != 0)
    {
        do
        {
            ++text;
            if (character == L'-')
            {
                if (negative)
                    return GUN_E_UNCONVERTIBLE;
                negative = true;
            }
            else
            {
                if (character < L'0' || character > L'9')
                    return GUN_E_UNCONVERTIBLE;
                digit = character - L'0';
            }
            accumulated = digit + accumulated * 10;
            character = *text;
        } while (character != 0);
        if (negative)
        {
            *value = -(int)accumulated;
            return S_OK;
        }
    }
    *value = (int)accumulated;
    return S_OK;
}

// 0x100025a0. A-F and a-f both count as c - 0x57, which is right for a-f only (A is -22); 'x'
// multiplies by sixteen and adds the last digit again ("0x1f" is 0x1f, "1x" is 0x11). The value
// wraps around on overflow. Writers of the protocol use lower case "0x%x" (0x1001c7a0).
HRESULT GunParseHexW(const wchar_t* text, int* value)
{
    unsigned long accumulated = 0;
    unsigned long digit = 0;
    wchar_t character = *text;
    while (character != 0)
    {
        ++text;
        if (character >= L'0' && character <= L'9')
            digit = character - L'0';
        else if ((character >= L'A' && character <= L'F') || (character >= L'a' && character <= L'f'))
            digit = character - 0x57;
        else if (character != L'x')
            return GUN_E_UNCONVERTIBLE;
        accumulated = accumulated * 16 + digit;
        character = *text;
    }
    *value = (int)accumulated;
    return S_OK;
}

// The six bits of each character are appended above the bits not yet written; every
// full byte is written, lowest first.
// Retail: 0x10002660
HRESULT GunDecodeText(const wchar_t* text, unsigned char* buffer, int size, int* length)
{
    wchar_t character = *text;
    unsigned long bits = 0;
    unsigned char* out = buffer;
    if (character != 0)
    {
        int written = 0;
        unsigned long bitCount = 0;
        do
        {
            ++text;
            unsigned long value;
            if (character >= L'a' && character <= L'z')
                value = character - 0x61;
            else if (character >= L'A' && character <= L'Z')
                value = character - 0x27;
            else if (character >= L'0' && character <= L'9')
                value = character + 4;
            else if (character == L'!')
                value = 0x3e;
            else if (character == L'.')
                value = 0x3f;
            else
                return GUN_E_UNCONVERTIBLE;
            bits |= value << bitCount;
            bitCount += 6;
            if (bitCount >= 8)
            {
                if (written >= size)
                    return GUN_E_BUFFERTOOSMALL;
                *out++ = (unsigned char)bits;
                ++written;
                bits >>= 8;
                bitCount -= 8;
            }
            character = *text;
        } while (character != 0);
        if (bitCount != 0 && bits != 0)
            return GUN_E_UNCONVERTIBLE;
    }
    *length = (int)(out - buffer);
    return S_OK;
}

// Three bytes give four characters, a last group of one or two bytes two or three;
// each group must leave room for the NUL. The NUL is written also for Length 0, whatever Size is.
// Retail: 0x10002790
HRESULT GunEncodeText(char* buffer, int size, const unsigned char* data, unsigned long length)
{
    char* out = buffer;
    for (unsigned long index = 0; index < length; index += 3)
    {
        unsigned long count = length - index;
        unsigned long bits;
        if (count >= 3)
        {
            count = 3;
            bits = data[index] | (data[index + 1] << 8) | (data[index + 2] << 16);
        }
        else if (count == 2)
        {
            bits = data[index] | (data[index + 1] << 8);
        }
        else
        {
            bits = data[index];
        }
        const unsigned char digits[4] = {
            (unsigned char)(bits & 0x3f),
            (unsigned char)((bits >> 6) & 0x3f),
            (unsigned char)((bits >> 12) & 0x3f),
            (unsigned char)((bits >> 18) & 0x3f),
        };
        if ((int)((out - buffer) + count + 1) >= size)
            return GUN_E_BUFFERTOOSMALL;
        for (unsigned long digit = 0; digit < count + 1; ++digit)
        {
            // The original checks each digit against the alphabet's size (0x10002835); a six-bit
            // digit always passes.
            if (digits[digit] >= 0x40)
                return E_INVALIDARG;
            *out++ = g_GunTextAlphabet[digits[digit]];
        }
    }
    *out = '\0';
    return S_OK;
}

int GunStrICmp(const char* left, const char* right)
{
    int leftChar;
    int rightChar;
    do
    {
        leftChar = (unsigned char)(*left++);
        rightChar = (unsigned char)(*right++);
        if (leftChar >= 'A' && leftChar <= 'Z')
            leftChar += 'a' - 'A';
        if (rightChar >= 'A' && rightChar <= 'Z')
            rightChar += 'a' - 'A';
    } while (leftChar != 0 && leftChar == rightChar);
    return leftChar - rightChar;
}
