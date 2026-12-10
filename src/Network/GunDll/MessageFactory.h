// The way between message objects and the bytes on the wire: a message's UTF-8 text for
// sending, and the parse of a received text into a message object of the type its element
// names.
//
// Retail: gundll.dll, the message factory, its name lookup, the parse and the serialisation of a
// message.

#pragma once

#include <windows.h>

class CGunMessage;
class CXmlDocument;

// The type code of the first entry of g_GunMessageNames whose element name equals name
// case-insensitively; 0 when there is none.
unsigned long __stdcall GunMessageCodeFromName(const char* name);

// A new message of type built on document, which it then owns; null for a type
// without a class (and when memory runs out). The classes of Freelancer's paths are built as
// themselves, every other type of the original's factory as a generic message.
CGunMessage* __stdcall GunCreateMessage(unsigned long type, CXmlDocument* document);

// data (size bytes, the last one NUL) parsed into a message. E_INVALIDARG for a null or empty
// buffer or a missing NUL, the parser's result for bad XML, GUN_E_MISSINGOBJECT for an unknown
// element, E_OUTOFMEMORY for a known element without a class, else the message's Parse result
// (a message whose Parse fails is deleted).
HRESULT __stdcall GunParseMessage(const char* data, unsigned long size, CGunMessage** message);

// The message's UTF-8 text (its NUL included) in a new block; the block starts at 500
// bytes and is doubled while it is too small.
HRESULT __stdcall GunSerializeMessage(CGunMessage* message, char** bytes, unsigned long* length);
