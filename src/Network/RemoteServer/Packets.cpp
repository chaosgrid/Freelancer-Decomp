// RemoteServer's channel registrators under the names its connection calls; each forwards to
// the shared registrator (PacketRegistry.cpp).
//
// Retail: RemoteServer.dll.

#include "../RemoteCommon/PacketRegistry.h"

int RegisterCommonPackets(CPacketFactory* packetFactory) {
    return RPCRegisterCommonPackets(packetFactory);
}

int RegisterClientPackets(CPacketFactory* packetFactory) {
    return RPCRegisterClientPackets(packetFactory);
}

int RegisterServerPackets(CPacketFactory* packetFactory) {
    return RPCRegisterServerPackets(packetFactory);
}
