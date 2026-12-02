// TString<N>: the fixed-size string of Common.dll, a length at +0 and N characters.
//
// On its own so that a header that needs only the string (common_universe.h) does not have to pull
// common_reputation.h and, through common_text.h, windows.h.
//
// Retail: Common.dll, template TString (mangled ?$TString@$0BA@ for N = 16).

#pragma once

// TString<N> on its own so a header that only needs the fixed-size string (common_universe.h)
// does not have to pull common_reputation.h and, through common_text.h, <windows.h>.

#include <cstring>

// Retail TString<N>: length at +0, chars at +4. Mangle ?$TString@$0BA@ for N=16.
template <unsigned n>
struct FixedString  // retail: TString
{
    unsigned length;
    char data[n];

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
};
