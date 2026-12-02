// TextOrEmpty: a C string, or "" (L"" for a wide one) when the pointer is null.
//
// For the places that pass a possibly-null name or message on to code that needs a string. The
// pointer is read once per call.
//
// Port-only: names the inline `p != nullptr ? p : ""` the original compiles at each place.

#pragma once

inline char const* TextOrEmpty(char const* text)
{
    return text != nullptr ? text : "";
}

inline wchar_t const* TextOrEmpty(wchar_t const* text)
{
    return text != nullptr ? text : L"";
}
