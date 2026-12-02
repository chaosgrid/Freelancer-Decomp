// String-table access through FLServer's list of resource DLLs. An "ids" value carries the DLL
// index in its high word and the string id in its low word, the scheme the game's data files
// use (strid_name, ids_info).
//
// Retail: FLServer.exe.

#pragma once

#include <windows.h>
#include <vector>

// .data:00429e5c — the loaded resource DLLs in load order (std::vector<HMODULE>; built empty by
// the CRT initializer .text:00417430, storage freed by its atexit thunk 00417460).
extern std::vector<HMODULE> g_ResourceDlls;

// Appends Module and returns its ids base, (index << 16).
unsigned int AddResourceDll(HMODULE module);

// Reads string Id of Module's RT_STRING table (block (Id >> 4) + 1,
// language 0) into Buf. Returns the copied length (at most BufChars - 1, terminated), or the
// string's length when Buf is null; 0 when the resource is missing (Buf[0] = 0 then) or when
// BufChars < 1 with a buffer.
int LoadResourceString(HMODULE module, unsigned int id, wchar_t* buf, int bufChars);

// LoadResourceString on the DLL named by Ids' high word. An index
// outside g_ResourceDlls reads module NULL with the unmasked Ids. Unused is never read (both
// retail callers pass 0).
int LoadIDsString(void* unused, unsigned int ids, wchar_t* buf, int bufChars);
