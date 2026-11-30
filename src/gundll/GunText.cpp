// String copies, code page conversions, GUID strings, number parsing and the 64-character coding.
//
// Retail: gundll.dll, string helpers (0x10001d90..0x1000287f).

#include "GunText.h"

#include "GunMemory.h"
#include "gun_protocol.h"

#include <string.h>
#include <wchar.h>

// 0x10001d90
char* GunStrDupA(const char* Text)
{
    if (Text == nullptr)
        return nullptr;
    char* const Copy = static_cast<char*>(GunAlloc(strlen(Text) + 1));
    if (Copy == nullptr)
        return nullptr;
    char* Out = Copy;
    char Character;
    do
    {
        Character = *Text++;
        *Out++ = Character;
    } while (Character != '\0');
    return Copy;
}

// 0x10001dd0
wchar_t* GunStrDupW(const wchar_t* Text)
{
    if (Text == nullptr)
        return nullptr;
    wchar_t* const Copy = static_cast<wchar_t*>(GunAlloc(wcslen(Text) * 2 + 2));
    if (Copy == nullptr)
        return nullptr;
    wcscpy(Copy, Text);
    return Copy;
}

// 0x10001e10. Characters without an ANSI form are replaced by 'X' and reported.
HRESULT GunWideToAnsi(const wchar_t* Text, char* Buffer, int Size, int* Length)
{
    char Default = 'X';
    BOOL bUsedDefault = FALSE;
    const int Written = WideCharToMultiByte(CP_ACP, 0, Text, -1, Buffer, Size, &Default, &bUsedDefault);
    if (Written == 0)
        return HRESULT_FROM_WIN32(GetLastError());
    if (bUsedDefault != FALSE)
        return GUN_E_UNCONVERTIBLE;
    if (Length != nullptr)
        *Length = Written;
    return S_OK;
}

// 0x10001f90. The XML reader uses it to compare element names as ANSI (0x1001cd10, 0x1001cec0).
HRESULT GunNarrowInPlace(wchar_t* Text, unsigned long Length, unsigned long* NarrowLength)
{
    unsigned long Written = 0;
    char Narrow[0x80];
    if (Text == nullptr)
        return S_OK;
    if (Length + 1 >= 0x80)
        return GUN_E_STRINGTOOLONG;
    const HRESULT Result = GunWideToAnsi(Text, Narrow, sizeof(Narrow), reinterpret_cast<int*>(&Written));
    if (Result >= 0)
    {
        memcpy(Text, Narrow, Written);
        *NarrowLength = Written;
    }
    return Result;
}

// 0x10002020. The last error is read twice, as the original does (0x1000204c, 0x1000205c).
HRESULT GunWideToUtf8(const wchar_t* Text, char* Buffer, int Size, int* Length)
{
    const int Written = WideCharToMultiByte(CP_UTF8, 0, Text, -1, Buffer, Size, nullptr, nullptr);
    if (Written == 0)
    {
        if (GetLastError() == ERROR_INSUFFICIENT_BUFFER)
            return GUN_E_BUFFERTOOSMALL;
        return HRESULT_FROM_WIN32(GetLastError());
    }
    *Length = Written;
    return S_OK;
}

// 0x10002080
HRESULT GunWideToUtf8Alloc(const wchar_t* Text, char** Utf8, int* Length)
{
    int Written = 0;
    if (Text == nullptr)
        return S_OK;
    const int Size = WideCharToMultiByte(CP_UTF8, 0, Text, -1, nullptr, 0, nullptr, nullptr);
    char* const Buffer = static_cast<char*>(GunAlloc(Size));
    if (Buffer == nullptr)
        return E_OUTOFMEMORY;
    const HRESULT Result = GunWideToUtf8(Text, Buffer, Size, &Written);
    if (Result < 0)
    {
        GunFree(Buffer);
        return Result;
    }
    *Utf8 = Buffer;
    if (Length != nullptr)
        *Length = Written;
    return Result;
}

// 0x100021d0. The receive path passes the byte count of the text as Capacity (0x10008e60).
HRESULT GunUtf8ToWide(const char* Text, int Capacity, wchar_t** Wide)
{
    if (Text == nullptr)
        return S_OK;
    wchar_t* const Buffer = static_cast<wchar_t*>(GunAlloc(Capacity * 2));
    if (Buffer == nullptr)
        return E_OUTOFMEMORY;
    if (MultiByteToWideChar(CP_UTF8, 0, Text, -1, Buffer, Capacity) != 0)
    {
        *Wide = Buffer;
        return S_OK;
    }
    const HRESULT Result = HRESULT_FROM_WIN32(GetLastError());
    GunFree(Buffer);
    return Result;
}

// 0x10002260. Used only by DllUnregisterServer (0x10001030).
HRESULT GunGuidToAnsiAlloc(const GUID* Guid, char** Text)
{
    char Ansi[40];
    wchar_t Wide[40];
    if (StringFromGUID2(*Guid, Wide, 40) == 0)
        return HRESULT_FROM_WIN32(GetLastError());
    if (WideCharToMultiByte(CP_ACP, 0, Wide, -1, Ansi, 40, nullptr, nullptr) == 0)
        return HRESULT_FROM_WIN32(GetLastError());
    char* const Copy = GunStrDupA(Ansi);
    *Text = Copy;
    return Copy != nullptr ? S_OK : E_OUTOFMEMORY;
}

// 0x10002300
HRESULT GunGuidToWideAlloc(const GUID* Guid, wchar_t** Text)
{
    wchar_t Wide[40];
    if (StringFromGUID2(*Guid, Wide, 40) == 0)
        return HRESULT_FROM_WIN32(GetLastError());
    wchar_t* const Copy = GunStrDupW(Wide);
    *Text = Copy;
    return Copy != nullptr ? S_OK : E_OUTOFMEMORY;
}

// 0x10002480. A '-' may stand anywhere, once; it makes the result negative and, like every
// character, multiplies the value by ten and adds the last digit again ("1-2" is -112). The value
// wraps around on overflow.
HRESULT GunParseDecimalW(const wchar_t* Text, int* Value)
{
    wchar_t Character = *Text;
    unsigned long Accumulated = 0;
    unsigned long Digit = 0;
    bool bNegative = false;
    if (Character != 0)
    {
        do
        {
            ++Text;
            if (Character == L'-')
            {
                if (bNegative)
                    return GUN_E_UNCONVERTIBLE;
                bNegative = true;
            }
            else
            {
                if (Character < L'0' || Character > L'9')
                    return GUN_E_UNCONVERTIBLE;
                Digit = Character - L'0';
            }
            Accumulated = Digit + Accumulated * 10;
            Character = *Text;
        } while (Character != 0);
        if (bNegative)
        {
            *Value = -static_cast<int>(Accumulated);
            return S_OK;
        }
    }
    *Value = static_cast<int>(Accumulated);
    return S_OK;
}

// 0x100025a0. A-F and a-f both count as c - 0x57, which is right for a-f only (A is -22); 'x'
// multiplies by sixteen and adds the last digit again ("0x1f" is 0x1f, "1x" is 0x11). The value
// wraps around on overflow. Writers of the protocol use lower case "0x%x" (0x1001c7a0).
HRESULT GunParseHexW(const wchar_t* Text, int* Value)
{
    unsigned long Accumulated = 0;
    unsigned long Digit = 0;
    wchar_t Character = *Text;
    while (Character != 0)
    {
        ++Text;
        if (Character >= L'0' && Character <= L'9')
            Digit = Character - L'0';
        else if ((Character >= L'A' && Character <= L'F') || (Character >= L'a' && Character <= L'f'))
            Digit = Character - 0x57;
        else if (Character != L'x')
            return GUN_E_UNCONVERTIBLE;
        Accumulated = Accumulated * 16 + Digit;
        Character = *Text;
    }
    *Value = static_cast<int>(Accumulated);
    return S_OK;
}

// 0x10002660. The six bits of each character are appended above the bits not yet written; every
// full byte is written, lowest first.
HRESULT GunDecodeText(const wchar_t* Text, unsigned char* Buffer, int Size, int* Length)
{
    wchar_t Character = *Text;
    unsigned long Bits = 0;
    unsigned char* Out = Buffer;
    if (Character != 0)
    {
        int Written = 0;
        unsigned long BitCount = 0;
        do
        {
            ++Text;
            unsigned long Value;
            if (Character >= L'a' && Character <= L'z')
                Value = Character - 0x61;
            else if (Character >= L'A' && Character <= L'Z')
                Value = Character - 0x27;
            else if (Character >= L'0' && Character <= L'9')
                Value = Character + 4;
            else if (Character == L'!')
                Value = 0x3e;
            else if (Character == L'.')
                Value = 0x3f;
            else
                return GUN_E_UNCONVERTIBLE;
            Bits |= Value << BitCount;
            BitCount += 6;
            if (BitCount >= 8)
            {
                if (Written >= Size)
                    return GUN_E_BUFFERTOOSMALL;
                *Out++ = static_cast<unsigned char>(Bits);
                ++Written;
                Bits >>= 8;
                BitCount -= 8;
            }
            Character = *Text;
        } while (Character != 0);
        if (BitCount != 0 && Bits != 0)
            return GUN_E_UNCONVERTIBLE;
    }
    *Length = static_cast<int>(Out - Buffer);
    return S_OK;
}

// 0x10002790. Three bytes give four characters, a last group of one or two bytes two or three;
// each group must leave room for the NUL. The NUL is written also for Length 0, whatever Size is.
HRESULT GunEncodeText(char* Buffer, int Size, const unsigned char* Data, unsigned long Length)
{
    char* Out = Buffer;
    for (unsigned long Index = 0; Index < Length; Index += 3)
    {
        unsigned long Count = Length - Index;
        unsigned long Bits;
        if (Count >= 3)
        {
            Count = 3;
            Bits = Data[Index] | (Data[Index + 1] << 8) | (Data[Index + 2] << 16);
        }
        else if (Count == 2)
        {
            Bits = Data[Index] | (Data[Index + 1] << 8);
        }
        else
        {
            Bits = Data[Index];
        }
        const unsigned char Digits[4] = {
            static_cast<unsigned char>(Bits & 0x3f),
            static_cast<unsigned char>((Bits >> 6) & 0x3f),
            static_cast<unsigned char>((Bits >> 12) & 0x3f),
            static_cast<unsigned char>((Bits >> 18) & 0x3f),
        };
        if (static_cast<int>((Out - Buffer) + Count + 1) >= Size)
            return GUN_E_BUFFERTOOSMALL;
        for (unsigned long Digit = 0; Digit < Count + 1; ++Digit)
        {
            // The original checks each digit against the alphabet's size (0x10002835); a six-bit
            // digit always passes.
            if (Digits[Digit] >= 0x40)
                return E_INVALIDARG;
            *Out++ = GGunTextAlphabet[Digits[Digit]];
        }
    }
    *Out = '\0';
    return S_OK;
}
