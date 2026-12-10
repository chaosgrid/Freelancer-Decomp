// Declaration of the exported HandleConnectError, through which remoteserver.dll reports the
// DirectPlay connect result to the client.
//
// Retail: freelancer.exe.

#pragma once

// Stores the DirectPlay connect HRESULT in g_ConnectResult. Its only caller is remoteserver.dll,
// which imports it by name and calls it from its CDPClient::OnConnect override whenever the
// HRESULT is non-zero. Undecorated export, hence extern "C".
extern "C" __declspec(dllexport) void __cdecl HandleConnectError(long result);

// WaitForServerResponse is declared in LoginMgr.h next to the globals it polls and defined in
// ConnectHandshake.cpp.
