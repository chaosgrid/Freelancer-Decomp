// The server's message of the day (g_Motd) and the call that saves it to motd.dat.
//
// Retail: FLServer.exe.

#pragma once

#include <string>

// g_Motd is retail .data:0042787c, a std::wstring built empty by the static initializer
// .text:0040ab90 and destroyed by its atexit thunk .text:0040ac30.
extern std::wstring g_Motd;

// .text:0040ac80: writes g_Motd as raw UTF-16 (no BOM, no terminator) to
// <local user dir>\motd.dat through PlayerDB::MakeLocalUserPath.
void SaveMotd();
