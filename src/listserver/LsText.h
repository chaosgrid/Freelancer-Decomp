// Text helpers of the list server: UTF-8 checks, the cleaning and escaping of values that pass from
// one peer to another, the protocol's numbers and its 64-character coding of binary values.
//
// Port-only: the original game has no list server program.

#pragma once

#include <stddef.h>

#include <string>
#include <vector>

// True when length bytes of text are well-formed UTF-8: no overlong forms, no surrogates, nothing
// above U+10FFFF, no sequence cut at the end.
bool IsUTF8(const char* text, size_t length);

// The number of UTF-16 characters of well-formed UTF-8 text (a character above U+FFFF counts two).
size_t UTF16Length(const std::string& text);

// text with every control character (U+0000..U+001F, U+007F..U+009F), the line and paragraph
// separators (U+2028, U+2029) and the bidirectional controls (U+061C, U+200E, U+200F,
// U+202A..U+202E, U+2066..U+2069) replaced by a space.
std::string CleanText(const std::string& text);

// text in double quotes for the log, with '"' and '\' written as \" and \\.
std::string QuoteForLog(const std::string& text);

// True when every byte of text is printable ASCII (0x20..0x7e).
bool IsPrintableASCII(const std::string& text);

// Appends value to out with the four entities of the protocol (&amp; &lt; &gt; &quot;).
void AppendEscaped(std::string* out, const std::string& value);

// A decimal number as the protocol writes it ("%d"): an optional '-' and 1 to 10 digits within
// the signed 32-bit range.
bool ParseInt(const std::string& text, long* value);

// A correlation value as the protocol writes it ("0x%x"): "0x" and 1 to 8 hexadecimal digits.
bool ParseHex(const std::string& text, unsigned long* value);

// True for a dotted IPv4 address of four decimal numbers 0..255.
bool IsIPv4(const char* text);

// The 64-character coding of binary values (alphabet a-z A-Z 0-9 ! .; three bytes as one
// little-endian 24-bit number give four characters, least significant first; no padding).
void Encode64(const unsigned char* data, size_t length, std::string* out);
// False for a character outside the alphabet, left-over bits that are not zero, or more than
// maxBytes bytes.
bool Decode64(const std::string& text, size_t maxBytes, std::vector<unsigned char>* out);
