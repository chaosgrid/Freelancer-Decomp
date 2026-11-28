// The server's message of the day (GMotd) and the call that saves it to motd.dat.
//
// Retail: FLServer.exe.

#pragma once

#include <string>

// GMotd is retail .data:0042787c, a std::wstring built empty by the static initializer
// .text:0040ab90 and destroyed by its atexit thunk .text:0040ac30.
extern std::wstring GMotd;

// .text:0040ac80: writes GMotd as raw UTF-16 (no BOM, no terminator) to
// <local user dir>\motd.dat through PlayerDB::MakeLocalUserPath.
void SaveMotd();
