// Declarations of the DirectShow playback path of movie.dll: building and running the filter
// graph, and the state and cleanup helpers around it.
//
// Retail: movie.dll, Movie\MoviePlayer.cpp.

#pragma once

#include <windows.h>

// Builds the filter graph with WM ASF Reader, calls Run, returns while playback continues.
long __cdecl BuildAndRunWmAsfGraph(HWND hwnd, int fullscreen, const char* path);

// Logs when Code < 0. Returns true when Code < 0.
bool __cdecl Movie_LogNegativeCode(long code, const char* file, int line);

// Returns the playback flag.
bool __cdecl Movie_IsPlaying();

// Releases the COM pointers and restores the window procedure.
void __cdecl Movie_ReleaseComAndRestoreWndProc();

// Empty.
void __cdecl Movie_Nop();
