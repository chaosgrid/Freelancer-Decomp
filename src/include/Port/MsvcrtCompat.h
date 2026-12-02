// MsvcrtAtoi and MsvcrtWtoi: atoi and _wtoi with the 32-bit wraparound of the retail MSVCRT.DLL.
//
// Retail modules import atoi, atol and _wtoi from the system MSVCRT.DLL: the classic loops that
// skip whitespace, take one optional sign and accumulate total = 10 * total + digit with no
// overflow check. The UCRT the port links saturates instead. Data files store 32-bit hash ids in
// decimal (m_ShipArchetype = 2806013121) and retail reads them back through the wrap, so the port
// must too. The measurements against the system msvcrt.dll are below.
//
// Port-only: compatibility shim for the UCRT.

#pragma once

// Retail modules import atoi/atol/_wtoi from the system MSVCRT.DLL (e.g. Common.dll
// .text:06310851, Server.dll .text:06d47626, freelancer.exe .text:005ab80c). Those are the
// classic atox.c/wtox.c loops: skip whitespace, one optional sign, then
// total = 10*total + digit with NO overflow check, so the 32-bit total wraps modulo 2^32.
// The port links the UCRT, whose atoi/_wtoi saturate to INT_MAX/INT_MIN since VS2015.
// Data files store 32-bit hash ids in decimal (e.g. m_ShipArchetype = 2806013121) and retail
// reads them back through that wrap; the UCRT would clamp them to 0x7fffffff.
//
// Measured against the system msvcrt.dll (every byte / every BMP code unit):
//   atoi/atol: "2806013121" -> -1488954175, "4294967296" -> 0, "-2806013121" -> 1488954175,
//              "99999999999" -> 1215752191. Whitespace is exactly 0x09-0x0d and 0x20;
//              digits are exactly '0'-'9' (atol is the same function: long is 32-bit).
//   _wtoi/_wtol: same wrap, no length limit. Whitespace is 0x09-0x0d, 0x20, 0xa0, 0x1680,
//              0x180e, 0x2000-0x200a, 0x2028, 0x2029, 0x202f, 0x205f, 0x3000. Digits are the
//              18 ten-digit runs of the CRT's _wchartodigit (ASCII, Arabic-Indic, ...,
//              Mongolian, fullwidth), all 180 code units confirmed.
// Both helpers use explicit tables so the result does not depend on the process locale.

inline int MsvcrtAtoi(char const* text)
{
    unsigned char c = (unsigned char)(*text);
    while (c == ' ' || (c >= 0x09 && c <= 0x0d))
        c = (unsigned char)(*++text);

    unsigned char const sign = c;
    if (c == '-' || c == '+')
        c = (unsigned char)(*++text);

    // Unsigned accumulation gives the same bits as the 32-bit signed wrap without UB.
    unsigned int total = 0;
    while (c >= '0' && c <= '9')
    {
        total = 10 * total + (unsigned int)(c - '0');
        c = (unsigned char)(*++text);
    }

    if (sign == '-')
        total = 0 - total;
    return (int)total;
}

// The CRT's _wchartodigit: value 0-9, or -1 when the code unit is not a decimal digit.
inline int MsvcrtWideCharToDigit(wchar_t c)
{
    static unsigned short const digitZeros[] = {
        0x0030, 0x0660, 0x06f0, 0x0966, 0x09e6, 0x0a66, 0x0ae6, 0x0b66, 0x0c66,
        0x0ce6, 0x0d66, 0x0e50, 0x0ed0, 0x0f20, 0x1040, 0x17e0, 0x1810, 0xff10,
    };
    unsigned int const code = (unsigned int)c;
    for (unsigned int index = 0; index < sizeof(digitZeros) / sizeof(digitZeros[0]); ++index)
    {
        if (code < digitZeros[index])
            return -1;
        if (code < digitZeros[index] + 10u)
            return (int)(code - digitZeros[index]);
    }
    return -1;
}

inline bool MsvcrtIsWideSpace(wchar_t c)
{
    unsigned int const code = (unsigned int)c;
    return (code >= 0x09 && code <= 0x0d) || code == 0x20 || code == 0xa0 || code == 0x1680 ||
           code == 0x180e || (code >= 0x2000 && code <= 0x200a) || code == 0x2028 ||
           code == 0x2029 || code == 0x202f || code == 0x205f || code == 0x3000;
}

inline int MsvcrtWtoi(wchar_t const* text)
{
    wchar_t c = *text;
    while (MsvcrtIsWideSpace(c))
        c = *++text;

    wchar_t const sign = c;
    if (c == L'-' || c == L'+')
        c = *++text;

    unsigned int total = 0;
    int digit = MsvcrtWideCharToDigit(c);
    while (digit != -1)
    {
        total = 10 * total + (unsigned int)digit;
        c = *++text;
        digit = MsvcrtWideCharToDigit(c);
    }

    if (sign == L'-')
        total = 0 - total;
    return (int)total;
}
