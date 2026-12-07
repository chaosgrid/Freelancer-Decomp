// The list server's reader of received messages: a small parser for the subset of XML that the list
// server library writes, with fixed limits and without recursion.
//
// Accepted: one root element at the first byte; start tags with double-quoted attributes;
// empty-element tags; end tags that repeat the start tag's name exactly; whitespace (space, tab,
// CR, LF) before each attribute, around '=', before '>' and '/>', between child elements and after
// the root. Values decode the four entities &quot; &amp; &lt; &gt;. Refused: text other than
// whitespace inside an element, any other '&' sequence, a raw '<' in a value, comments,
// declarations, more than XML_MAX_DEPTH levels, more than XML_MAX_ELEMENTS elements, more than
// XML_MAX_ATTRIBUTES attributes on one element. Names start with a letter and go on with letters,
// digits and '_' (ASCII).
//
// Port-only: the original game has no list server program.

#pragma once

#include <stddef.h>

#include <string>
#include <vector>

const int XML_MAX_DEPTH = 4;                // HostData > HostData > New > Item
const size_t XML_MAX_ELEMENTS = 64;
const size_t XML_MAX_ATTRIBUTES = 63;       // as the list server library's reader
const size_t XML_MAX_ELEMENT_NAME = 126;
const size_t XML_MAX_ATTRIBUTE_NAME = 127;

struct XMLAttribute
{
    std::string Name;
    std::string Value;      // entities decoded; UTF-8 as received
};

struct XMLElement
{
    std::string Name;
    std::vector<XMLAttribute> Attributes;
    int Parent;             // index in XMLMessage::Elements; -1 for the root
};

struct XMLMessage
{
    std::vector<XMLElement> Elements;       // in document order; the root first
};

// Parses length bytes of text (the message without its NUL). False with a short reason otherwise.
bool ParseXML(const char* text, size_t length, XMLMessage* document, const char** error);

// The first child of parent whose name matches; -1 when there is none.
int FindChild(const XMLMessage& document, int parent, const char* name);
// The first attribute of element whose name matches; null when there is none.
const std::string* FindAttribute(const XMLMessage& document, int element, const char* name);

// Names compared without regard to the case of A to Z, as the list server library compares them.
bool NameEquals(const std::string& name, const char* other);
