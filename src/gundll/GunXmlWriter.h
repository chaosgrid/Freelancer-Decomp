// The XML writer primitives of gundll.dll: bounded formatting into a UTF-16 buffer and the
// escaping of attribute values.
//
// Writers format with _snwprintf / _vsnwprintf and a character limit: a result that does not fit
// is 0xC1120002. Only '"', '&', '<' and '>' are escaped; names are written as they are.
//
// Retail: gundll.dll, 0x1001c660, 0x1001dae0, 0x1002af80.

#pragma once

#include <windows.h>

class CXmlDocument;

// 0x1001c660 (__cdecl): Format into Buffer (MaxChars characters); Length receives the characters
// written. 0xC1120002 when the text does not fit.
HRESULT __cdecl GunXmlPrintf(wchar_t* Buffer, int MaxChars, int* Length, const wchar_t* Format, ...);

// 0x1002af80: Text with the four characters replaced by entities. *Escaped is Text itself when
// nothing needs escaping (and null for null Text); otherwise a new block the caller frees.
HRESULT __stdcall GunXmlEscape(const wchar_t* Text, wchar_t** Escaped);

// 0x1001dae0, the tree writer's variant: with Escaped null only the length is computed; Length,
// when not null, receives the escaped length in characters. Document is not read.
HRESULT __stdcall GunXmlEscapeTree(CXmlDocument* Document, const wchar_t* Text, wchar_t** Escaped,
                                   unsigned long* Length);
