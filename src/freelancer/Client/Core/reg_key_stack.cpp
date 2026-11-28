// Implementation of the registry key stack: the stack's constructor and destructor, opening or
// creating one path component on top of the previous key, and closing the chain.
//
// The class is described in reg_key_stack.h.
//
// Retail: freelancer.exe, the inline registry key stack of its callers.

#include "Core/reg_key_stack.h"

#include <string.h>

// DAT_006143b0 (reg_key_stack.h).
char const* G_FreelancerRegKey = "Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0";

FRegKeyStack::FRegKeyStack()
    : Depth(0)
{
    CloseAll();
    Keys[Depth] = HKEY_CURRENT_USER;
    ++Depth;
}

FRegKeyStack::~FRegKeyStack()
{
    CloseAll();
}

// FUN_005687c0.
HKEY FRegKeyStack::Pop()
{
    if (Depth > 0)
    {
        --Depth;
        return Keys[Depth];
    }
    return nullptr;
}

// FUN_005687e0.
void FRegKeyStack::CloseAll()
{
    while (Depth > 0)
    {
        --Depth;
        RegCloseKey(Keys[Depth]);
    }
}

// FUN_00568810.
void FRegKeyStack::PopClose()
{
    if (Depth > 0)
    {
        --Depth;
        RegCloseKey(Keys[Depth]);
    }
}

// FUN_00568830.
HKEY FRegKeyStack::Open(char const* SubKey, REGSAM Access)
{
    if (Depth <= 0 || Keys[Depth - 1] == nullptr || Depth >= 32)
        return nullptr;
    HKEY Key = nullptr;
    if (RegOpenKeyExA(Keys[Depth - 1], SubKey, 0, Access, &Key) != ERROR_SUCCESS)
        return nullptr;
    Keys[Depth] = Key;
    ++Depth;
    return Key;
}

// Inline in FUN_0056daa0 and FUN_00567350.
HKEY FRegKeyStack::Create(char const* SubKey, REGSAM Access)
{
    if (Depth <= 0 || Keys[Depth - 1] == nullptr || Depth >= 32)
        return nullptr;
    HKEY Key = nullptr;
    DWORD Disposition = 0;
    char Class[] = ""; // DAT_005c865c
    if (RegCreateKeyExA(Keys[Depth - 1], SubKey, 0, Class, 0, Access, nullptr, &Key,
                        &Disposition) != ERROR_SUCCESS)
        return nullptr;
    Keys[Depth] = Key;
    ++Depth;
    return Key;
}

// FUN_005b6630.
HKEY FRegKeyStack::Top() const
{
    return Depth > 0 ? Keys[Depth - 1] : nullptr;
}

// FUN_005b6b90.
LONG FRegKeyStack::SetString(char const* Name, char const* Value)
{
    return RegSetValueExA(Top(), Name, 0, REG_SZ, reinterpret_cast<BYTE const*>(Value),
                          static_cast<DWORD>(strlen(Value) + 1));
}
