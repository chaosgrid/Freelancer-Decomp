// Server-module plumbing: loading the server DLL, the interfaces the client talks to, and the
// start and stop of the server connection.
//
// Retail: freelancer.exe, network\ServerConnect.cpp.

#pragma once

// The loaded interfaces stay inside ServerConnect.cpp; the ones the client talks to are
// g_Server / g_ChatServer (LoginMgr.h).

struct IServer;
class IChatServer;

IServer* LoadServerModule(char const* dllName);
IServer* GetLoadedServer();
IChatServer* GetLoadedChatServer();
void FreeServerModule();

bool StartServer(char const* iniPath);
void ShutdownServerConnection();

// Accessor for the callers that still take an untyped pointer (g_Server).
IServer* GetLocalServerInterface();

// The server half of the client frame tick: when g_Server is set and ShouldSkipLocalServerTick
// does not hold the local server, Update then ElapseTime.
void TickLocalServer(float deltaSeconds);
