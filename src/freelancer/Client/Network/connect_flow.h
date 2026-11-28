// Declarations of the connect paths: connect to the server, log in, or both.
//
// Retail: freelancer.exe, the connect functions of the client.

#pragma once

// Retail connect paths (all cdecl, all on the static CLoginMgr):
//   FUN_005a8770 -> ConnectToServer   StartServer + CLoginMgr::Connect, error dialog on failure
//   FUN_005a8840 -> LoginToServer     CLoginMgr::Login (single player retries with account
//                                     creation), error dialog on failure
//   FUN_005a8960 -> ConnectAndLogin   both
bool ConnectToServer(char const* IniPath);
bool LoginToServer();
bool ConnectAndLogin(char const* IniPath);
