// The server's message of the day (g_Motd) and the call that saves it to motd.dat.
//
// Retail: FLServer.exe.

#pragma once

#include <string>

// The message of the day, empty at startup.
extern std::wstring g_Motd;

// Writes g_Motd as raw UTF-16 (no BOM, no terminator) to
// <local user dir>\motd.dat through PlayerDB::MakeLocalUserPath.
void SaveMotd();
