// The part of DALib.dll's public ABI that needs neither the engine nor the render-pipeline
// headers: the DALIB_API macro, the two error hooks and Startup / OpenData / CloseData /
// Shutdown.
//
// DALib.h includes it and adds the subsystem globals; Net.h needs only this part. Split out
// because Render/IRenderPipeline.h pulls the DirectX 8 headers (d3d8types.h), and every MFC
// translation unit already has d3d9types.h through afxwin.h: the two define the same enums, so
// FLServer.exe's MFC code can include this header and Net.h, but never DALib.h.
//
// Retail: DALib.dll.

#pragma once

#include <windows.h>

#ifdef DALIB_EXPORTS
#define DALIB_API __declspec(dllexport)
#else
#define DALIB_API __declspec(dllimport)
#endif

using FatalErrorFnType = void(__cdecl*)(unsigned int, const char*);
using CriticalWarningFnType = bool(__cdecl*)(unsigned int, const char*);

DALIB_API extern FatalErrorFnType g_FatalErrorFn;  // retail: FatalErrorFn
DALIB_API extern CriticalWarningFnType g_CriticalWarningFn;  // retail: CriticalWarningFn

namespace DALib
{
    // Startup phases (retail DALib.dll.c @ 0x1160): DACOM INI → SystemContainer QIs →
    // g_Sound +0xA4(hwnd,0x113) / +0xAC / g_Streamer +0x0C desc 0x18 → Engine → g_FXEffectLibrary.
    DALIB_API bool __cdecl Startup(HWND hwnd, const char* iniPath);
    DALIB_API void __cdecl OpenData(const char* dataPath);
    DALIB_API void __cdecl CloseData();
    DALIB_API void __cdecl Shutdown(HWND hwnd);
}
