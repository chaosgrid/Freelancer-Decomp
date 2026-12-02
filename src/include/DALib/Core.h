// The part of DALib.dll's public ABI that needs neither the engine nor the render-pipeline
// headers: the DALIB_API macro, the FileSystem AGGDESC, the two error hooks and Startup / OpenData
// / CloseData / Shutdown.
//
// DALib.h includes it and adds the subsystem globals; dalib_net.h needs only this part. Split out
// because render/IRenderPipeline.h pulls the DirectX 8 headers (d3d8types.h), and every MFC
// translation unit already has d3d9types.h through afxwin.h: the two define the same enums, so
// FLServer.exe's MFC code can include this header and dalib_net.h, but never DALib.h.
//
// Retail: DALib.dll.

#pragma once

#include <windows.h>

#ifdef DALIB_EXPORTS
#define DALIB_API __declspec(dllexport)
#else
#define DALIB_API __declspec(dllimport)
#endif

// Retail DALib::OpenData AGGDESC size 0x34 @ 0x1610 — ReadFile DOS FileSystem factory.
struct FileSystemAggDesc
{
    unsigned long size;
    const char* componentName;
    const char* backendName;
    const char* dataPath;
    unsigned long access;            // +0x10 GENERIC_READ (0x80000000)
    unsigned long shareMode;         // +0x14 FILE_SHARE_READ (1)
    unsigned long security;          // +0x18
    unsigned long creation;          // +0x1C OPEN_EXISTING (3)
    unsigned long flags;             // +0x20 0x08000080
    unsigned long templateFile;      // +0x24
    unsigned long parent;            // +0x28
    unsigned long extra;             // +0x2C
    unsigned long findHandle;        // +0x30 0xFFFFFFFF or WIN32 find handle
};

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
