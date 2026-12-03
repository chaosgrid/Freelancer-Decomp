// The XML reader of gundll.dll: GunXMLParse, which builds a document (XmlDocument.h) from
// received text, and the entity decoding. The lexer and the handler are internal to the
// parser source.
//
// Retail: gundll.dll, driver and handler (0x1001cb50, 0x1001ccc0..0x1001d0ff), lexer
// (0x1002e2a0..0x1002ef2f).

#pragma once

#include <windows.h>

class CXmlDocument;

// 0x1001cfb0: replaces the four entities in Text (Length characters) in place and writes the NUL;
// 0xC1121C06 for any other '&'. Length and Text without '&' are left alone (OutLength is then
// not written).
HRESULT __stdcall GunXMLDecodeEntities(wchar_t* text, unsigned long length, unsigned long* outLength);

// 0x1001cb50: parses Length characters of Text into a new document. With bTakeText the document
// takes Text on success (the caller keeps it on failure); without it Text is copied first.
// ErrorLine / ErrorColumn receive the position of a syntax error when not null.
HRESULT __stdcall GunXMLParse(wchar_t* text, int length, bool takeText, CXmlDocument** document,
                              int* errorLine, int* errorColumn);
