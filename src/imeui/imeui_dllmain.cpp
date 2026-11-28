// The DLL entry point of imeui.dll; on attach it disables thread notifications and nothing else.
//
// Retail: imeui.dll, DllMain.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// Retail FUN_06716c80. The old CRT TLS flag is zero: imeui owns no TLS.
BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(Instance);
    return TRUE;
}
