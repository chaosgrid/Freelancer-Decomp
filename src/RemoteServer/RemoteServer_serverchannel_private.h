// Internal declaration of RpcReceiveServerChannel, the channel-2 receiver that RemoteServer's
// packet handler calls (implemented in RemoteServer_serverchannel.cpp).
//
// Retail: RemoteServer.dll.

#pragma once

class FPacketBase;
class IClient;

// Internal channel-2 receiver. The caller retains packet ownership and releases it.
void RpcReceiveServerChannel(unsigned int ClientId, FPacketBase* Packet, IClient* Client);
