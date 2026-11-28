// Declaration of the multiplayer session test used by the automatic login.
//
// Retail: freelancer.exe, FUN_005accb0.

#pragma once

struct FServerInfo;

// FUN_005accb0 (cdecl): true when the server record's +0x28 and +0x98 are both non-zero. Sole
// caller: FUN_005b20a0 with &DAT_0067e84c, the login manager's current server.
bool MenuMpSessionIsReady(FServerInfo const* Server);
