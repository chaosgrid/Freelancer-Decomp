// Text helpers of gundll.dll: string copies, UTF-16 to ANSI and UTF-8 and back, GUID strings,
// decimal and hexadecimal numbers, the 64-character coding of binary values, and the
// case-insensitive compare of names.
//
// Copies are allocated with GunAlloc and freed with GunFree. Conversion failures are returned as
// HRESULT_FROM_WIN32(GetLastError()), which is 0 when the last error is 0.
//
// Retail: gundll.dll, string helpers (0x10001d90..0x1000287f), GunStrICmp (0x10037bf0).

#pragma once

#include <windows.h>

// 0x10001d90: a copy of Text; null for null Text or when the allocation fails.
char* GunStrDupA(const char* text);
// 0x10001dd0: a copy of Text; null for null Text or when the allocation fails.
wchar_t* GunStrDupW(const wchar_t* text);

// 0x10001e10: Text into Buffer (Size bytes) in the ANSI code page; 0xC112000C when a character
// has no ANSI form. Length, when not null, receives the bytes written, the NUL included.
HRESULT GunWideToAnsi(const wchar_t* text, char* buffer, int size, int* length);
// 0x10001f90: converts Text in place to ANSI (the bytes overwrite the start of Text). Length is
// Text's length in characters and must be below 0x7f (0xC1120005); NarrowLength receives the bytes
// written, the NUL included. Does nothing for null Text.
HRESULT GunNarrowInPlace(wchar_t* text, unsigned long length, unsigned long* narrowLength);

// 0x10002020: Text into Buffer (Size bytes) as UTF-8; 0xC1120002 when Buffer is too small.
// Length receives the bytes written, the NUL included.
HRESULT GunWideToUTF8(const wchar_t* text, char* buffer, int size, int* length);
// 0x10002080: Text as UTF-8 in a new block. Length, when not null, receives the bytes, the NUL
// included. S_OK and nothing written for null Text.
HRESULT GunWideToUTF8Alloc(const wchar_t* text, char** utf8, int* length);
// 0x100021d0: Text (UTF-8, NUL-terminated) as UTF-16 in a new block of Capacity characters.
// S_OK and nothing written for null Text.
HRESULT GunUTF8ToWide(const char* text, int capacity, wchar_t** wide);

// 0x10002260: the "{...}" form of Guid in the ANSI code page, in a new block. *Text is written,
// null when the copy fails (E_OUTOFMEMORY).
HRESULT GunGUIDToAnsiAlloc(const GUID* guid, char** text);
// 0x10002300: the "{...}" form of Guid in a new block. *Text is written, null when the copy fails
// (E_OUTOFMEMORY).
HRESULT GunGUIDToWideAlloc(const GUID* guid, wchar_t** text);

// 0x10002480: a decimal number; 0xC112000C for anything but digits and one '-'.
HRESULT GunParseDecimalW(const wchar_t* text, int* value);
// 0x100025a0: a hexadecimal number; 0xC112000C for anything but digits, A-F, a-f and 'x'.
HRESULT GunParseHexW(const wchar_t* text, int* value);

// 0x10002660: the bytes coded in Text (64-character coding) into Buffer (Size bytes); Length
// receives the bytes written. 0xC112000C for a character outside the alphabet or left-over bits
// that are not zero, 0xC1120002 when Buffer is too small.
HRESULT GunDecodeText(const wchar_t* text, unsigned char* buffer, int size, int* length);
// 0x10002790: Length bytes of Data in the 64-character coding into Buffer (Size bytes, the NUL
// included); 0xC1120002 when Buffer is too small.
HRESULT GunEncodeText(char* buffer, int size, const unsigned char* data, unsigned long length);

// 0x10037bf0 in the "C" locale (the library never calls setlocale): case-insensitive compare that
// folds A-Z only. Returns 0 for equal names.
int GunStrICmp(const char* left, const char* right);
