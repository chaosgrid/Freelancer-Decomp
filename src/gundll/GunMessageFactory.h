// The way between message objects and the bytes on the wire: a message's UTF-8 text for
// sending, and the parse of a received text into a message object of the type its element
// names.
//
// Retail: gundll.dll, 0x10008de0, 0x10008e60, factory 0x10008f80, name lookup 0x1001b110.

#pragma once

#include <windows.h>

class CGunMessage;
class CXmlDocument;

// 0x1001b110: the type code of the first entry of g_GunMessageNames whose element name equals Name
// case-insensitively; 0 when there is none.
unsigned long __stdcall GunMessageCodeFromName(const char* name);

// 0x10008f80: a new message of Type built on Document, which it then owns; null for a type
// without a class (and when memory runs out). The classes of Freelancer's paths are built as
// themselves, every other type of the original's factory as a generic message.
CGunMessage* __stdcall GunCreateMessage(unsigned long type, CXmlDocument* document);

// 0x10008e60: Data (Size bytes, the last one NUL) parsed into a message. E_INVALIDARG for a null
// or empty buffer or a missing NUL, the parser's result for bad XML, 0xC112000E for an unknown
// element, E_OUTOFMEMORY for a known element without a class, else the message's Parse result
// (a message whose Parse fails is deleted).
HRESULT __stdcall GunParseMessage(const char* data, unsigned long size, CGunMessage** message);

// 0x10008de0: the message's UTF-8 text (its NUL included) in a new block; the block starts at 500
// bytes and is doubled while it is too small.
HRESULT __stdcall GunSerializeMessage(CGunMessage* message, char** bytes, unsigned long* length);
