// The registrators of the packet types, one per channel, compiled into both RemoteClient.dll and
// RemoteServer.dll (the counterpart of rpclocal's PacketRegistry.cpp).
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#pragma once

class CPacketFactory;

// Each registers its channel's packet types with packetFactory in the native order, ignores
// every RegisterType result and returns 0; a null packetFactory returns 4.
int RPCRegisterCommonPackets(CPacketFactory* packetFactory);
int RPCRegisterServerPackets(CPacketFactory* packetFactory);
int RPCRegisterClientPackets(CPacketFactory* packetFactory);
