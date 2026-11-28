// Entry header of the DirectPlay 8 transport layer shared by RemoteClient.dll and
// remoteserver.dll: it pulls in the transport classes and the packet registry, declares
// remoteserver's C exports GetServerInterface and GetChatServerInterface and includes
// remoteclient.h.
//
// Both DLLs are built from one codebase (Network\) with different defines (FL_SERVER for
// RemoteClient.dll).
//
// Retail: RemoteClient.dll and remoteserver.dll, Network\ sources.

#pragma once

#include <vector>
#include <windows.h>

// Forward declarations for external DirectPlay and interface types
#include "dalib_net.h"
#include "rpc_packet.h"   // EFlPacket, the packet id space

class IClient;
class IChatClient;
struct IServer;
class IChatServer;
// ============================================================================
// g) RemoteClient.dll server-side exports; declarations live in one public header.
// ============================================================================
#include "remoteclient.h"

// ============================================================================
// h) remoteserver.dll (client-side DirectPlay 8 transport) C exports
//
// Undecorated C exports returning the client's RPC connection to the remote server.
// ============================================================================
extern "C" {
    IServer* GetServerInterface();
    IChatServer* GetChatServerInterface();
}
