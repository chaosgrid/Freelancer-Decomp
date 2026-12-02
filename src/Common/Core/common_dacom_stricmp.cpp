// Calls DACOM.DLL's stricmp from a file of its own, so that no other file sees the import next to
// the CRT's declaration of the same POSIX name.
//
// Retail's Common.dll imports DACOM.DLL!stricmp for the StringCache intern tree and many other
// lookups. See common_dacom_stricmp.h.
//
// Retail: Common.dll, import of DACOM.DLL!stricmp.

// Retail IAT entry PTR 0639902c; callers include the StringCache intern tree (find 06333ea0,
// insert 06333f30, node insert 063341a0).

extern "C" __declspec(dllimport) int __cdecl stricmp(const char* left, const char* right);

int CallDacomStricmp(const char* left, const char* right)
{
    return stricmp(left, right);
}
