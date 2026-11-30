// Bounded formatting and the escaping of attribute values.
//
// Retail: gundll.dll, 0x1001c660, 0x1001dae0, 0x1002af80.

#include "GunXmlWriter.h"

#include "GunMemory.h"
#include "gun_protocol.h"

#include <stdarg.h>
#include <stdio.h>
#include <wchar.h>

namespace
{
    // The entity texts of 0x1002af80 (0x10049ae4..0x10049b08) and of 0x1001dae0 (0x1004a924..
    // 0x1004a948): the same strings in two places.
    const wchar_t GEntityQuot[] = L"&quot;";
    const wchar_t GEntityAmp[] = L"&amp;";
    const wchar_t GEntityLt[] = L"&lt;";
    const wchar_t GEntityGt[] = L"&gt;";

    const wchar_t* EntityOf(wchar_t Character)
    {
        switch (Character)
        {
        case L'"':
            return GEntityQuot;
        case L'&':
            return GEntityAmp;
        case L'<':
            return GEntityLt;
        case L'>':
            return GEntityGt;
        default:
            return nullptr;
        }
    }
}

// 0x1001c660
HRESULT __cdecl GunXmlPrintf(wchar_t* Buffer, int MaxChars, int* Length, const wchar_t* Format, ...)
{
    va_list Arguments;
    va_start(Arguments, Format);
    const int Written = _vsnwprintf(Buffer, MaxChars, Format, Arguments);
    va_end(Arguments);
    if (Written < 0)
        return GUN_E_BUFFERTOOSMALL;
    *Length = Written;
    return S_OK;
}

// 0x1002af80. The new block has room for every replacement: (length + 5 * count) characters and
// the NUL.
HRESULT __stdcall GunXmlEscape(const wchar_t* Text, wchar_t** Escaped)
{
    if (Text == nullptr)
    {
        *Escaped = nullptr;
        return S_OK;
    }
    unsigned long Specials = 0;
    unsigned long Length = 0;
    for (; Text[Length] != 0; ++Length)
    {
        if (EntityOf(Text[Length]) != nullptr)
            ++Specials;
    }
    if (Specials == 0)
    {
        *Escaped = const_cast<wchar_t*>(Text);
        return S_OK;
    }
    wchar_t* const Out = static_cast<wchar_t*>(GunAlloc((Length + Specials * 5) * 2 + 2));
    if (Out == nullptr)
        return E_OUTOFMEMORY;
    unsigned long Written = 0;
    for (unsigned long Index = 0; Index < Length; ++Index)
    {
        const wchar_t* const Entity = EntityOf(Text[Index]);
        if (Entity != nullptr)
        {
            wcscpy(&Out[Written], Entity);
            Written += static_cast<unsigned long>(wcslen(Entity));
        }
        else
        {
            Out[Written++] = Text[Index];
        }
    }
    Out[Written] = 0;
    *Escaped = Out;
    return S_OK;
}

// 0x1001dae0. A null Text writes null through Escaped without testing it (0x1001daff); the tree
// writer never passes one.
HRESULT __stdcall GunXmlEscapeTree(CXmlDocument* Document, const wchar_t* Text, wchar_t** Escaped,
                                   unsigned long* LengthOut)
{
    (void)Document;
    wchar_t* Out = nullptr;
    if (Text == nullptr)
    {
        *Escaped = nullptr;
        return S_OK;
    }
    unsigned long Specials = 0;
    unsigned long Length = 0;
    for (; Text[Length] != 0; ++Length)
    {
        if (EntityOf(Text[Length]) != nullptr)
            ++Specials;
    }
    if (Specials == 0)
    {
        if (Escaped != nullptr)
            *Escaped = const_cast<wchar_t*>(Text);
        if (LengthOut != nullptr)
            *LengthOut = static_cast<unsigned long>(wcslen(Text));
        return S_OK;
    }
    if (Escaped != nullptr)
    {
        Out = static_cast<wchar_t*>(GunAlloc((Length + Specials * 5) * 2 + 2));
        if (Out == nullptr)
            return E_OUTOFMEMORY;
    }
    unsigned long Written = 0;
    for (unsigned long Index = 0; Index < Length; ++Index)
    {
        const wchar_t* const Entity = EntityOf(Text[Index]);
        if (Entity != nullptr)
        {
            const unsigned long EntityLength = static_cast<unsigned long>(wcslen(Entity));
            if (Escaped != nullptr)
                wcsncpy(&Out[Written], Entity, EntityLength);
            Written += EntityLength;
        }
        else
        {
            if (Escaped != nullptr)
                Out[Written] = Text[Index];
            ++Written;
        }
    }
    if (Escaped != nullptr)
    {
        Out[Written] = 0;
        *Escaped = Out;
    }
    if (LengthOut != nullptr)
        *LengthOut = Written;
    return S_OK;
}
