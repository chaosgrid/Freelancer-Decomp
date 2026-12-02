// CallDacomStricmp: the case-insensitive string compare that retail imports from DACOM.DLL.
// Common, ReadFile and x86math each define it in their own source file, the one file of the
// module that declares the import.
//
// Retail: Common.dll, ReadFile.dll and x86math.dll, import of DACOM.DLL!stricmp.

#pragma once

// Retail IAT entry: DACOM.DLL!stricmp, PTR 0639902c.

int CallDacomStricmp(const char* left, const char* right);
