// Implementation of the registry key stack: the stack's constructor and destructor, opening or
// creating one path component on top of the previous key, and closing the chain.
//
// The class is described in RegKeyStack.h.
//
// Retail: freelancer.exe, the inline registry key stack of its callers.

#include "RegKeyStack.h"

#include <string.h>

// The key path every user passes first (RegKeyStack.h).
char const* g_FreelancerRegKey = "Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0";

RegKeyStack::RegKeyStack()
    : m_Depth(0)
{
    CloseAll();
    m_Keys[m_Depth] = HKEY_CURRENT_USER;
    ++m_Depth;
}

RegKeyStack::~RegKeyStack()
{
    CloseAll();
}

// Retail: 0x005687c0
HKEY RegKeyStack::Pop()
{
    if (m_Depth > 0)
    {
        --m_Depth;
        return m_Keys[m_Depth];
    }
    return nullptr;
}

// Retail: 0x005687e0
void RegKeyStack::CloseAll()
{
    while (m_Depth > 0)
    {
        --m_Depth;
        RegCloseKey(m_Keys[m_Depth]);
    }
}

// Retail: 0x00568810
void RegKeyStack::PopClose()
{
    if (m_Depth > 0)
    {
        --m_Depth;
        RegCloseKey(m_Keys[m_Depth]);
    }
}

// Retail: 0x00568830
HKEY RegKeyStack::Open(char const* subKey, REGSAM access)
{
    if (m_Depth <= 0 || m_Keys[m_Depth - 1] == nullptr || m_Depth >= 32)
        return nullptr;
    HKEY key = nullptr;
    if (RegOpenKeyExA(m_Keys[m_Depth - 1], subKey, 0, access, &key) != ERROR_SUCCESS)
        return nullptr;
    m_Keys[m_Depth] = key;
    ++m_Depth;
    return key;
}

// Inline in the character and server tables of the select pages.
HKEY RegKeyStack::Create(char const* subKey, REGSAM access)
{
    if (m_Depth <= 0 || m_Keys[m_Depth - 1] == nullptr || m_Depth >= 32)
        return nullptr;
    HKEY key = nullptr;
    DWORD disposition = 0;
    char classObject[] = "";
    if (RegCreateKeyExA(m_Keys[m_Depth - 1], subKey, 0, classObject, 0, access, nullptr, &key,
                        &disposition) != ERROR_SUCCESS)
        return nullptr;
    m_Keys[m_Depth] = key;
    ++m_Depth;
    return key;
}

// Retail: 0x005b6630
HKEY RegKeyStack::Top() const
{
    return m_Depth > 0 ? m_Keys[m_Depth - 1] : nullptr;
}

// Retail: 0x005b6b90
LONG RegKeyStack::SetString(char const* name, char const* value)
{
    return RegSetValueExA(Top(), name, 0, REG_SZ, reinterpret_cast<BYTE const*>(value),
                          (DWORD)(strlen(value) + 1));
}
