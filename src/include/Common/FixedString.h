// TString<N>: the fixed-size string of Common.dll, a length at +0 and N characters.
//
// On its own so that a header that needs only the string (Universe.h) does not have to include
// Reputation.h.
//
// Retail: Common.dll, template TString (mangled ?$TString@$0BA@ for N = 16).

#pragma once

#include <cstring>

// Retail TString<N>: length at +0, chars at +4. Mangle ?$TString@$0BA@ for N=16.
template <unsigned n>
struct FixedString  // retail: TString
{
    unsigned length;
    char data[n];

    // The empty string: length 0, then the terminator at data[0]; the rest of data is left as
    // it is. The original writes these two stores inline wherever it default-constructs a
    // TString (Content.dll: the Act and Cnd constructors, FUN_06ed0160 / FUN_06ead6c0). A
    // member function and not a constructor: FixedString stays an aggregate inside packet and
    // save records.
    void Clear()
    {
        length = 0;
        data[0] = '\0';
    }

    // freelancer.exe 0x004c9610 (inlined per-N template instantiation): compares Data against a
    // plain C string. Retail walks two bytes per loop iteration (an unrolled strcmp); this port
    // does the equivalent one byte at a time. A null Str matches only an empty TString.
    bool operator==(char const* str) const
    {
        if (str == nullptr)
            return length == 0;
        unsigned i = 0;
        for (;; ++i)
        {
            if (data[i] != str[i])
                return false;
            if (data[i] == '\0')
                return true;
        }
    }

    // Common.dll FUN_062fb910 (the N=64 instance; inlined elsewhere, e.g. CommReferrable and
    // Server.dll pub::Translate{Good,Ship}ToMsgIdPrefix; FUN_06306020 is the same as a free
    // function): a null Str empties the string; otherwise strlen clamped to N-1, copied, then
    // Data[Len] = 0.
    FixedString& operator=(char const* str)
    {
        if (str == nullptr)
        {
            length = 0;
            data[0] = '\0';
            return *this;
        }
        unsigned len = (unsigned)strlen(str);
        if (len >= n)
            len = n - 1;
        memcpy(data, str, len);
        data[len] = '\0';
        length = len;
        return *this;
    }

    // Content.dll FUN_06eec250 (the N=64 instance, RET 4; Content's Gcs.cpp): tail appended,
    // clamped so the string keeps at most N-1 chars; a null tail appends nothing.
    void Append(char const* tail)
    {
        if (tail == nullptr)
            return;
        unsigned int const room = n - length;
        unsigned int count = (unsigned int)strlen(tail);
        if (count >= room)
            count = room - 1;
        memcpy(data + length, tail, count);
        data[length + count] = '\0';
        length += count;
    }
};
