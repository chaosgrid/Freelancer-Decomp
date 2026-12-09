// Bounded formatting and the escaping of attribute values.
//
// Retail: gundll.dll, 0x1001c660, 0x1001dae0, 0x1002af80.

#include "XMLWriter.h"

#include "GunMemory.h"
#include "GunDll/Protocol.h"

#include <stdarg.h>
#include <stdio.h>
#include <wchar.h>

// Helpers local to this file.
namespace
{
    // The entity texts of 0x1002af80 (0x10049ae4..0x10049b08) and of 0x1001dae0 (0x1004a924..
    // 0x1004a948): the same strings in two places.
    const wchar_t g_EntityQuot[] = L"&quot;";
    const wchar_t g_EntityAmp[] = L"&amp;";
    const wchar_t g_EntityLt[] = L"&lt;";
    const wchar_t g_EntityGt[] = L"&gt;";

    const wchar_t* EntityOf(wchar_t character)
    {
        switch (character)
        {
        case L'"':
            return g_EntityQuot;
        case L'&':
            return g_EntityAmp;
        case L'<':
            return g_EntityLt;
        case L'>':
            return g_EntityGt;
        default:
            return nullptr;
        }
    }
} // namespace

// Retail: 0x1001c660
HRESULT __cdecl GunXMLPrintf(wchar_t* buffer, int maxChars, int* length, const wchar_t* format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    const int written = _vsnwprintf(buffer, maxChars, format, arguments);
    va_end(arguments);
    if (written < 0)
        return GUN_E_BUFFERTOOSMALL;
    *length = written;
    return S_OK;
}

// The new block has room for every replacement: (length + 5 * count) characters and
// the NUL.
// Retail: 0x1002af80
HRESULT __stdcall GunXMLEscape(const wchar_t* text, wchar_t** escaped)
{
    if (text == nullptr)
    {
        *escaped = nullptr;
        return S_OK;
    }
    unsigned long specials = 0;
    unsigned long length = 0;
    for (; text[length] != 0; ++length)
    {
        if (EntityOf(text[length]) != nullptr)
            ++specials;
    }
    if (specials == 0)
    {
        *escaped = const_cast<wchar_t*>(text);
        return S_OK;
    }
    wchar_t* const out = static_cast<wchar_t*>(GunAlloc((length + specials * 5) * 2 + 2));
    if (out == nullptr)
        return E_OUTOFMEMORY;
    unsigned long written = 0;
    for (unsigned long index = 0; index < length; ++index)
    {
        const wchar_t* const entity = EntityOf(text[index]);
        if (entity != nullptr)
        {
            wcscpy(&out[written], entity);
            written += (unsigned long)wcslen(entity);
        }
        else
        {
            out[written++] = text[index];
        }
    }
    out[written] = 0;
    *escaped = out;
    return S_OK;
}

// 0x1001dae0. A null Text writes null through Escaped without testing it (0x1001daff); the tree
// writer never passes one.
HRESULT __stdcall GunXMLEscapeTree(CXmlDocument* document, const wchar_t* text, wchar_t** escaped,
                                   unsigned long* lengthOut)
{
    (void)document;
    wchar_t* out = nullptr;
    if (text == nullptr)
    {
        *escaped = nullptr;
        return S_OK;
    }
    unsigned long specials = 0;
    unsigned long length = 0;
    for (; text[length] != 0; ++length)
    {
        if (EntityOf(text[length]) != nullptr)
            ++specials;
    }
    if (specials == 0)
    {
        if (escaped != nullptr)
            *escaped = const_cast<wchar_t*>(text);
        if (lengthOut != nullptr)
            *lengthOut = (unsigned long)wcslen(text);
        return S_OK;
    }
    if (escaped != nullptr)
    {
        out = static_cast<wchar_t*>(GunAlloc((length + specials * 5) * 2 + 2));
        if (out == nullptr)
            return E_OUTOFMEMORY;
    }
    unsigned long written = 0;
    for (unsigned long index = 0; index < length; ++index)
    {
        const wchar_t* const entity = EntityOf(text[index]);
        if (entity != nullptr)
        {
            const unsigned long entityLength = (unsigned long)wcslen(entity);
            if (escaped != nullptr)
                wcsncpy(&out[written], entity, entityLength);
            written += entityLength;
        }
        else
        {
            if (escaped != nullptr)
                out[written] = text[index];
            ++written;
        }
    }
    if (escaped != nullptr)
    {
        out[written] = 0;
        *escaped = out;
    }
    if (lengthOut != nullptr)
        *lengthOut = written;
    return S_OK;
}
