// RemoteClient's own copies of the packet base classes (the refcounted root and CDAPacket) and
// of the packet factory's registry and allocator. RemoteClient does not link rpclocal.
//
// Retail: RemoteClient.dll.

#include "RPC/Packet.h"
#include "../RemoteCommon/remote_packet_codecs.h"
#include "../RemoteCommon/remote_server_channel_codecs.h"
#include "Common/CmnMisc.h" // SinglePlayer
#include "Port/TextOrEmpty.h"
#include <map>
#include <string>
#include <vector>
#include <list>
#include <iostream>

namespace {
// Native raw cache: Shutdown does not clear it or add another owning reference.
CPacketFactory* g_RemotePacketFactory = nullptr;
}

// =================================================================================================
// Base classes (RemoteClient's own copies; it does not link rpclocal)
// =================================================================================================

CRPCRefObject::~CRPCRefObject() {}

unsigned int CRPCRefObject::Release() {
    if (m_UsageCount == 0) return 0;
    if (--m_UsageCount == 0) {
        delete this;
        return 0;
    }
    return m_UsageCount;
}

CDAPacket::CDAPacket(unsigned int inPacketID) {
    Field_0x08 = nullptr;
    m_PacketID = inPacketID;
    m_MarshalCursor = 0;
    m_MarshalError = 0;
}

CDAPacket::~CDAPacket() {}

unsigned int CDAPacket::Encode(unsigned char** bufferHolder, unsigned int capacity, unsigned int* outLength) {
    // Retail 06b4e7b0.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    return stream.FinishEncodeSuccess(outLength);
}
unsigned int CDAPacket::Decode(const unsigned char* buffer, unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    return stream.Finish(outLength, false);
}

void CDAPacket::Dump(std::ostream& out) const {}

CPacketFactory* RPCGetRemotePacketFactory() {
    if (g_RemotePacketFactory == nullptr) {
        g_RemotePacketFactory = new (std::nothrow) CPacketFactory;
    }
    return g_RemotePacketFactory;
}

// =================================================================================================
// CPacketFactory Implementation
// =================================================================================================

CPacketFactory::CPacketFactory() {
    // Native's dictionary call is inside construction: a throw unwinds the
    // already-constructed m_Types map, refcount base, then new-expression storage.
    RPCServerBuildHardpointDictionary();
}

CPacketFactory::~CPacketFactory() {
    for (auto& pair : m_Types) {
        delete pair.second;
    }
    m_Types.clear();
}

int CPacketFactory::RegisterType(unsigned int packetID, const char* name, PacketFactoryFn factory) {
    if (m_Types.find(packetID) != m_Types.end()) {
        return PACKET_REGISTER_DUPLICATE;
    }

    PacketTypeInfo* info = new PacketTypeInfo();
    info->factory = factory;
    info->name = TextOrEmpty(name);

    m_Types[packetID] = info;
    return 0;
}

int CPacketFactory::Allocate(unsigned int channel, unsigned int opcode, CDAPacket** outPacket) {
    if (!outPacket) return PACKET_ALLOCATE_NULL_OUT;

    const unsigned int packetID = ((channel & 0xffff) << 16) | (opcode & 0xffff);
    std::map<unsigned int, PacketTypeInfo*>::iterator it = m_Types.find(packetID);
    if (it == m_Types.end()) {
        return PACKET_ALLOCATE_UNKNOWN_TYPE;
    }

    return it->second->factory(outPacket);
}
