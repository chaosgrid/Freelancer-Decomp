// Internal declaration of RPCHandleServerPacket, the server packet receiver that RemoteServer's
// packet handler calls (implemented in RemoteServer_serverchannel.cpp).
//
// Retail: RemoteServer.dll.

#pragma once

class CDAPacket;
class IClient;

// Internal server packet receiver. The caller retains packet ownership and releases it.
void RPCHandleServerPacket(unsigned int clientID, CDAPacket* packet, IClient* client);
