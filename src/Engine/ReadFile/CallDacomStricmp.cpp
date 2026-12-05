// Wrapper around the stricmp that DACOM.DLL exports, kept in its own file so that the CRT's
// declaration of stricmp does not clash with the import.
//
// UTFWalker.cpp calls CallDacomStricmp where the retail UTF walker calls DACOM's stricmp.
//
// Port-only: file split forced by the CRT headers; retail imports the function directly.

extern "C" __declspec(dllimport) int __cdecl stricmp(const char* left, const char* right);

int CallDacomStricmp(const char* left, const char* right)
{
    return stricmp(left, right);
}
