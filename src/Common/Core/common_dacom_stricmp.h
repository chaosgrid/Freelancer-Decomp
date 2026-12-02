// CallDacomStricmp: the case-insensitive string compare that retail's Common.dll imports from
// DACOM.DLL.
//
// It is defined in common_dacom_stricmp.cpp, the one file that declares the import.
//
// Retail: Common.dll, import of DACOM.DLL!stricmp.

#pragma once

// Retail IAT entry: DACOM.DLL!stricmp, PTR 0639902c.

int CallDacomStricmp(const char* left, const char* right);
