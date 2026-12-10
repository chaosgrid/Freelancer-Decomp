// FixedString<N>: the fixed-size string of Common.dll, a length followed by N characters.
//
// On its own so that a header that needs only the string (Universe.h) does not have to include
// Reputation.h.
//
// Retail: Common.dll, template TString.

#pragma once

#include <cstring>

template <unsigned n>
struct FixedString  // retail: TString
{
    unsigned Length;
    char Data[n];

    // The empty string: length 0, then the terminator at data[0]; the rest of data is left as
    // it is. The original writes these two stores inline wherever it default-constructs the
    // string (in Content.dll, the Act and Cnd constructors). A member function, so that
    // FixedString stays an aggregate inside packet and save records.
    void Clear()
    {
        Length = 0;
        Data[0] = '\0';
    }

    // Compares Data against a plain C string, one byte at a time. A null str matches only an
    // empty string.
    bool operator==(char const* str) const
    {
        if (str == nullptr)
            return Length == 0;
        unsigned i = 0;
        for (;; ++i)
        {
            if (Data[i] != str[i])
                return false;
            if (Data[i] == '\0')
                return true;
        }
    }

    // A null str empties the string; otherwise strlen clamped to N-1, copied, then
    // Data[len] = 0. CCommReferrable and Server.dll's pub::Translate{Good,Ship}ToMsgIDPrefix
    // use it, among others.
    FixedString& operator=(char const* str)
    {
        if (str == nullptr)
        {
            Length = 0;
            Data[0] = '\0';
            return *this;
        }
        unsigned len = (unsigned)strlen(str);
        if (len >= n)
            len = n - 1;
        memcpy(Data, str, len);
        Data[len] = '\0';
        Length = len;
        return *this;
    }

    // Appends tail, clamped so the string keeps at most N-1 chars; a null tail appends nothing.
    // Content's Gcs.cpp uses it.
    void Append(char const* tail)
    {
        if (tail == nullptr)
            return;
        unsigned int const room = n - Length;
        unsigned int count = (unsigned int)strlen(tail);
        if (count >= room)
            count = room - 1;
        memcpy(Data + Length, tail, count);
        Data[Length + count] = '\0';
        Length += count;
    }
};
