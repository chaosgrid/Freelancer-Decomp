// The DLL entry point of imeui.dll; on attach it disables thread notifications and nothing else.
//
// Retail: imeui.dll, DllMain.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// The old CRT TLS flag is zero: imeui owns no TLS.
// Retail: 0x06716c80
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID Reserved)
{
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(instance);
    return TRUE;
}
