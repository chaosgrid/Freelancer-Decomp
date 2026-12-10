// Text helpers of gundll.dll: string copies, UTF-16 to ANSI and UTF-8 and back, GUID strings,
// decimal and hexadecimal numbers, the 64-character coding of binary values, and the
// case-insensitive compare of names.
//
// Copies are allocated with GunAlloc and freed with GunFree. Conversion failures are returned as
// HRESULT_FROM_WIN32(GetLastError()), which is 0 when the last error is 0.
//
// Retail: gundll.dll, the string helpers and GunStrICmp.

#pragma once

#include <windows.h>

// A copy of text; null for null text or when the allocation fails.
char* GunStrDupA(const char* text);
// A copy of text; null for null text or when the allocation fails.
wchar_t* GunStrDupW(const wchar_t* text);

// text into buffer (size bytes) in the ANSI code page; GUN_E_UNCONVERTIBLE when a character
// has no ANSI form. length, when not null, receives the bytes written, the NUL included.
HRESULT GunWideToAnsi(const wchar_t* text, char* buffer, int size, int* length);
// Converts text in place to ANSI (the bytes overwrite the start of text). length is text's
// length in characters and must be below 0x7f (GUN_E_STRINGTOOLONG); narrowLength receives the
// bytes written, the NUL included. Does nothing for null text.
HRESULT GunNarrowInPlace(wchar_t* text, unsigned long length, unsigned long* narrowLength);

// text into buffer (size bytes) as UTF-8; GUN_E_BUFFERTOOSMALL when buffer is too small.
// length receives the bytes written, the NUL included.
HRESULT GunWideToUTF8(const wchar_t* text, char* buffer, int size, int* length);
// text as UTF-8 in a new block. length, when not null, receives the bytes, the NUL
// included. S_OK and nothing written for null text.
HRESULT GunWideToUTF8Alloc(const wchar_t* text, char** utf8, int* length);
// text (UTF-8, NUL-terminated) as UTF-16 in a new block of capacity characters.
// S_OK and nothing written for null text.
HRESULT GunUTF8ToWide(const char* text, int capacity, wchar_t** wide);

// The "{...}" form of guid in the ANSI code page, in a new block. *text is written, null when
// the copy fails (E_OUTOFMEMORY).
HRESULT GunGUIDToAnsiAlloc(const GUID* guid, char** text);
// The "{...}" form of guid in a new block. *text is written, null when the copy fails
// (E_OUTOFMEMORY).
HRESULT GunGUIDToWideAlloc(const GUID* guid, wchar_t** text);

// A decimal number; GUN_E_UNCONVERTIBLE for anything but digits and one '-'.
HRESULT GunParseDecimalW(const wchar_t* text, int* value);
// A hexadecimal number; GUN_E_UNCONVERTIBLE for anything but digits, A-F, a-f and 'x'.
HRESULT GunParseHexW(const wchar_t* text, int* value);

// The bytes coded in text (64-character coding) into buffer (size bytes); length
// receives the bytes written. GUN_E_UNCONVERTIBLE for a character outside the alphabet or
// left-over bits that are not zero, GUN_E_BUFFERTOOSMALL when buffer is too small.
HRESULT GunDecodeText(const wchar_t* text, unsigned char* buffer, int size, int* length);
// length bytes of data in the 64-character coding into buffer (size bytes, the NUL
// included); GUN_E_BUFFERTOOSMALL when buffer is too small.
HRESULT GunEncodeText(char* buffer, int size, const unsigned char* data, unsigned long length);

// The runtime library's case-insensitive compare in the "C" locale (the library never calls
// setlocale): folds A-Z only. Returns 0 for equal names.
int GunStrICmp(const char* left, const char* right);
