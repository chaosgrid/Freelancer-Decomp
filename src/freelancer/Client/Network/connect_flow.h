// Declarations of the connect paths (connect to the server, log in, or both) and of the
// player list reset run before a connect and when it is torn down.
//
// Retail: freelancer.exe, Client\main.cpp and FUN_004c4a80 / FUN_004c4bc0.

#pragma once

// Retail connect paths (all cdecl, all on the static CLoginMgr):
//   FUN_005a8770 -> ConnectToServer   StartServer + CLoginMgr::Connect, error dialog on failure
//   FUN_005a8840 -> LoginToServer     CLoginMgr::Login (single player retries with account
//                                     creation), error dialog on failure
//   FUN_005a8960 -> ConnectAndLogin   both
bool ConnectToServer(char const* IniPath);
bool LoginToServer();
bool ConnectAndLogin(char const* IniPath);

// Retail connect UI list teardown FUN_004c4a80 / FUN_004c4bc0.
void PreConnectReset();
void TeardownConnectLists();
