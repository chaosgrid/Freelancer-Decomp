// String-table access through FLServer's list of resource DLLs. An "ids" value carries the DLL
// index in its high word and the string id in its low word, the scheme the game's data files
// use (strid_name, ids_info).
//
// Retail: FLServer.exe.

#pragma once

#include <windows.h>
#include <vector>

// The loaded resource DLLs in load order.
extern std::vector<HMODULE> g_ResourceDlls;

// Appends module and returns its ids base, (index << 16).
unsigned int AddResourceDll(HMODULE module);

// Reads string id of module's RT_STRING table (block (id >> 4) + 1,
// language 0) into buf. Returns the copied length (at most bufChars - 1, terminated), or the
// string's length when buf is null; 0 when the resource is missing (buf[0] = 0 then) or when
// bufChars < 1 with a buffer.
int LoadResourceString(HMODULE module, unsigned int id, wchar_t* buf, int bufChars);

// LoadResourceString on the DLL named by ids' high word. An index
// outside g_ResourceDlls reads module NULL with the unmasked ids. unused is never read (both
// callers pass 0).
int LoadIDsString(void* unused, unsigned int ids, wchar_t* buf, int bufChars);
