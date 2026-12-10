// Declarations of the connect paths (connect to the server, log in, or both) and of the
// player list reset run before a connect and when it is torn down.
//
// Retail: freelancer.exe, Client\main.cpp.

#pragma once

// The connect paths, all on the static CLoginMgr:
//   ConnectToServer   StartServer + CLoginMgr::Connect, error dialog on failure
//   LoginToServer     CLoginMgr::Login (single player retries with account creation), error
//                     dialog on failure
//   ConnectAndLogin   both
bool ConnectToServer(char const* iniPath);
bool LoginToServer();
bool ConnectAndLogin(char const* iniPath);

// The player list reset before a connect and when the connection is torn down.
void PreConnectReset();
void TeardownConnectLists();
