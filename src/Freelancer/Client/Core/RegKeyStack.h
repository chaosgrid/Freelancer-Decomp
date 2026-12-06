// RegKeyStack: a small stack of open registry keys, a depth and up to 32 HKEYs, that
// freelancer.exe keeps on the caller's stack.
//
// Every user starts it with HKEY_CURRENT_USER and opens (or creates) each path component on top
// of the previous one, so closing the stack closes the whole chain. Users: the character and
// server tables of the select pages, the login history, and the UIFastTable edge persistence.
// Retail has no class name for it (no vftable, no RTTI).
//
// Retail: freelancer.exe, the inline registry key stack of its callers.

#pragma once

#include <windows.h>

// The users' functions: PageCharacterSelect's CharacterTable (FUN_00567350), PageServerSelect's
// ServerTable (FUN_0056daa0), the login history (FUN_005b62a0), and the UIFastTable edge
// persistence it is handed to (FUN_0058c370 / FUN_0058c470).

struct RegKeyStack
{
    // The inline start every user spells: depth 0, FUN_005687e0 (a no-op on the empty stack),
    // then HKEY_CURRENT_USER pushed.
    RegKeyStack();
    // CloseAll -- the EH-protected teardown at every exit.
    ~RegKeyStack();

    // FUN_005687c0 -- the top key, removed without closing it; 0 when the stack is empty.
    HKEY Pop();
    // FUN_005687e0 -- close every key, top first (HKEY_CURRENT_USER included).
    void CloseAll();
    // FUN_00568810 -- close the top key and remove it.
    void PopClose();
    // FUN_00568830 (RET 8) -- RegOpenKeyExA(top, SubKey, 0, Access) pushed on success. 0 when
    // the stack is empty, its top is 0, it is full (32), or the open failed.
    HKEY Open(char const* subKey, REGSAM access);
    // The RegCreateKeyExA twin of Open that FUN_0056daa0 / FUN_00567350 spell inline: class
    // "" (DAT_005c865c), no options, no security attributes. Pushes whatever key the call
    // returned when it succeeded; 0 on the same refusals as Open.
    HKEY Create(char const* subKey, REGSAM access);
    // FUN_005b6630 -- the top key without popping it, 0 when the stack is empty (also spelled
    // inline as the `[stack + depth * 4]` read of FUN_0058c370 / FUN_0058c470).
    HKEY Top() const;
    // FUN_005b6b90 (RET 8) -- RegSetValueExA(Top(), Name, 0, REG_SZ, Value, strlen + 1).
    LONG SetString(char const* name, char const* value);

private:
    int m_Depth;       // +0x00
    HKEY m_Keys[32];   // +0x04
};

// DAT_006143b0 -- the .data pointer to the string at 0x005e1f64 that every user above passes as
// its first key. Never written.
extern char const* g_FreelancerRegKey;
