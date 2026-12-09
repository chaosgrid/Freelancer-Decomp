// IDS lookup from the resource DLLs: the high word of an id selects the registered module and
// the low word is the STRINGTABLE id.
//
// The module list is filled by WinMain (resources.dll) and the [Resources] entries of
// freelancer.ini. A raw UTF-16 resource of the same id is the fallback for text too long for
// a string table.
//
// Retail: freelancer.exe, the IDS string helpers.

#pragma once

#include <windows.h>

// Push the module (null included) onto the ids module list; returns the old element count
// << 16. Callers: WinMain (resources.dll) and the [Resources] loader (each DLL).
unsigned int RegisterIDsResourceModule(HMODULE module);
// The module the high word of ids names, null when the index is past the list.
HMODULE GetIDsResourceModule(unsigned int ids);

// Returns wchar count excluding NUL. dest may be null to query length.
unsigned int GetIDsStringW(unsigned int ids, wchar_t* dest, int destChars);

// Like GetIDsStringW, but when the id is missing from the module's STRINGTABLE it falls back to
// a raw UTF-16 resource (type 0x17) with the same numeric id, copied from its second word on.
// As in the original, the fallback writes dest without a null test.
unsigned int GetIDsStringWWithRawFallback(unsigned int ids, wchar_t* dest, int destChars);
