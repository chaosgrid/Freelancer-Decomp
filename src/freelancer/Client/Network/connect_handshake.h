// Declaration of the exported HandleConnectError, through which remoteserver.dll reports the
// DirectPlay connect result to the client.
//
// Retail: freelancer.exe, HandleConnectError (export ordinal 69).

#pragma once

// Retail HandleConnectError (.text:005a8760, export ordinal 69): stores the DirectPlay
// connect HRESULT in .data:0067ea50. Its only caller is retail remoteserver.dll, which imports
// it by name (IAT .rdata:06c0b124) from the CDPClient::OnConnect override at .text:06bd98e0
// whenever the HRESULT is non-zero. Undecorated export, hence extern "C".
extern "C" __declspec(dllexport) void __cdecl HandleConnectError(long result);

// WaitForServerResponse (.text:005a89b0) is declared in login_mgr.h next to the globals it
// polls and defined in connect_handshake.cpp.
