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

#include "Common/Text.h" // FmtStr, FmtStr::Val

// IDS lookup from resource DLLs (retail FUN_0057d800 / FUN_0057d980 / FUN_00434720).
// High word of Ids selects the registered HMODULE; low word is the STRINGTABLE id.

// FUN_0057d800: push the module (null included) onto the ids module list; returns the old
// element count << 16. Callers: WinMain (resources.dll), FUN_005b0c30 (each [Resources] DLL).
unsigned int RegisterIDsResourceModule(HMODULE module);
// FUN_0057d980 without the write-back: the module the high word of Ids names, null when the
// index is past the list.
HMODULE GetIDsResourceModule(unsigned int ids);

// Returns wchar count excluding NUL. Dest may be null to query length (retail FUN_00434720).
unsigned int GetIDsStringW(unsigned int ids, wchar_t* dest, int destChars);

// Retail FUN_004347e0: like GetIDsStringW, but when the id is missing from the module's
// STRINGTABLE it falls back to a raw UTF-16 RCDATA resource (type 0x17) with the same
// numeric id (retail FUN_0057d9c0), copied from its second word on. The fallback writes Dest
// without a null test, as retail does.
unsigned int GetIDsStringWWithRawFallback(unsigned int ids, wchar_t* dest, int destChars);
