// The XML reader of gundll.dll: GunXMLParse, which builds a document (XMLDocument.h) from
// received text, and the entity decoding. The lexer and the handler are internal to the
// parser source.
//
// Retail: gundll.dll, the XML reader: driver, handler and lexer.

#pragma once

#include <windows.h>

class CXmlDocument;

// Replaces the four entities in text (length characters) in place and writes the NUL;
// GUN_E_XML_AMPERSAND for any other '&'. A length of 0 and a text without '&' are left alone
// (outLength is then not written).
HRESULT __stdcall GunXMLDecodeEntities(wchar_t* text, unsigned long length, unsigned long* outLength);

// Parses length characters of text into a new document. With takeText the document takes text
// on success (the caller keeps it on failure); without it text is copied first.
// errorLine / errorColumn receive the position of a syntax error when not null.
HRESULT __stdcall GunXMLParse(wchar_t* text, int length, bool takeText, CXmlDocument** document,
                              int* errorLine, int* errorColumn);
