// Declaration of ComputeInitialEnvironment, the first state of the client.
//
// Retail: freelancer.exe, Client\main.cpp.

#pragma once

// WinMain hands the result to EnterClientState. Returns the first client state:
// CLIENT_STATE_MENU (the normal case), CLIENT_STATE_BASE or CLIENT_STATE_SPACE when the [Login]
// auto-login succeeded, CLIENT_STATE_QUIT when it failed.
int ComputeInitialEnvironment();
