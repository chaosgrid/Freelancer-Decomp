// RegKeyStack: a small stack of open registry keys, a depth and up to 32 HKEYs, that
// freelancer.exe keeps on the caller's stack.
//
// Every user starts it with HKEY_CURRENT_USER and opens (or creates) each path component on top
// of the previous one, so closing the stack closes the whole chain. Users: the character and
// server tables of the select pages, the login history, and the UIFastTable edge persistence.
// The original has no class name for it.
//
// Retail: freelancer.exe, the inline registry key stack of its callers.

#pragma once

#include <windows.h>

// The users' functions: PageCharacterSelect's CharacterTable, PageServerSelect's ServerTable, the
// login history (FLoginHistory::Load), and the UIFastTable edge persistence it is handed to
// (UIFastTableEdges::SaveToRegistry / LoadFromRegistry).

struct RegKeyStack
{
    // The inline start every user spells: depth 0, CloseAll (a no-op on the empty stack), then
    // HKEY_CURRENT_USER pushed.
    RegKeyStack();
    // CloseAll -- the EH-protected teardown at every exit.
    ~RegKeyStack();

    // The top key, removed without closing it; 0 when the stack is empty.
    HKEY Pop();
    // Close every key, top first (HKEY_CURRENT_USER included).
    void CloseAll();
    // Close the top key and remove it.
    void PopClose();
    // RegOpenKeyExA(top, subKey, 0, access) pushed on success. 0 when
    // the stack is empty, its top is 0, it is full (32), or the open failed.
    HKEY Open(char const* subKey, REGSAM access);
    // The RegCreateKeyExA twin of Open that the character and server tables spell inline: class
    // "", no options, no security attributes. Pushes whatever key the call returned when it
    // succeeded; 0 on the same refusals as Open.
    HKEY Create(char const* subKey, REGSAM access);
    // The top key without popping it, 0 when the stack is empty (also spelled inline in
    // UIFastTableEdges::SaveToRegistry / LoadFromRegistry).
    HKEY Top() const;
    // RegSetValueExA(Top(), name, 0, REG_SZ, value, strlen + 1).
    LONG SetString(char const* name, char const* value);

private:
    int m_Depth;
    HKEY m_Keys[32];
};

// The key path every user above passes as its first key. Never written.
extern char const* g_FreelancerRegKey;
