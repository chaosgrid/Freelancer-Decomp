// The packet registration and base-class members that RemoteServer defines itself because
// rpclocal does not export them: CPacketFactory::RegisterType, the packet base's encode and
// decode, and the channel registrators.
//
// Retail: RemoteServer.dll.

#include "RPC/Packet.h"
#include "../RemoteCommon/remote_packet_codecs.h"
#include "../RemoteCommon/remote_server_channel_codecs.h"
#include <map>
#include "Common/INIReader.h"
#include "Common/PhySys.h"

int RegisterCommonPackets(CPacketFactory* packetFactory) {
    return RPCRegisterCommonPackets(packetFactory);
}

// Packet factory and packet-base members that RemoteServer defines itself (rpclocal does not export
// them).

int CPacketFactory::RegisterType(unsigned int packetID, const char* name, PacketFactoryFn factory) {
    std::map<unsigned int, PacketTypeInfo*>::iterator it = m_Types.lower_bound(packetID);
    if (it != m_Types.end() && it->first == packetID) {
        return 0x42; // PACKET_REGISTER_DUPLICATE
    }
    PacketTypeInfo* info = new PacketTypeInfo;
    info->factory = factory;
    info->name = name;
    m_Types.insert(it, std::map<unsigned int, PacketTypeInfo*>::value_type(packetID, info));
    return 0;
}

CDAPacket::CDAPacket(unsigned int inPacketID) : m_PacketID(inPacketID) {
    m_MarshalCursor = 0;
    m_MarshalError = 0;
    Field_0x08 = nullptr;
}
CDAPacket::~CDAPacket() {}
void CDAPacket::Dump(std::ostream& out) const {}
unsigned int CDAPacket::Encode(unsigned char** bufferHolder, unsigned int capacity, unsigned int* outLength) {
    // Retail 06bebec0.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    return stream.FinishEncodeSuccess(outLength);
}
unsigned int CDAPacket::Decode(const unsigned char* buffer, unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    return stream.Finish(outLength, false);
}

int RegisterClientPackets(CPacketFactory* packetFactory) {
    return RPCRegisterClientPackets(packetFactory);
}

int RegisterServerPackets(CPacketFactory* packetFactory) {
    return RPCRegisterServerPackets(packetFactory);
}
