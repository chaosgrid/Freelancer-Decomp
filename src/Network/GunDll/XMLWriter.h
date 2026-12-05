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

// The writer formats that the message serialisers (GunMessages.cpp), the host data writers
// (GunMessageFields.cpp) and the tree writer (XMLDocument.cpp) share; one string each in the
// original's .rdata.
inline const wchar_t g_XMLFormatOpen[] = L"<%hs ";                // 0x10050c18
inline const wchar_t g_XMLFormatStringAttr[] = L"%hs=\"%ls\" ";   // 0x10050d08
inline const wchar_t g_XMLFormatEmptyEnd[] = L"/>";               // 0x100502b0
inline const wchar_t g_XMLFormatClose[] = L"</%hs> ";             // 0x10050244
inline const wchar_t g_XMLFormatTagEnd[] = L">";                  // 0x100502fc

// 0x1001c660 (__cdecl): Format into Buffer (MaxChars characters); Length receives the characters
// written. 0xC1120002 when the text does not fit.
HRESULT __cdecl GunXMLPrintf(wchar_t* buffer, int maxChars, int* length, const wchar_t* format, ...);

// 0x1002af80: Text with the four characters replaced by entities. *Escaped is Text itself when
// nothing needs escaping (and null for null Text); otherwise a new block the caller frees.
HRESULT __stdcall GunXMLEscape(const wchar_t* text, wchar_t** escaped);

// 0x1001dae0, the tree writer's variant: with Escaped null only the length is computed; Length,
// when not null, receives the escaped length in characters. Document is not read.
HRESULT __stdcall GunXMLEscapeTree(CXmlDocument* document, const wchar_t* text, wchar_t** escaped,
                                   unsigned long* length);
