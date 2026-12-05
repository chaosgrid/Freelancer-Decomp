// The packet base classes (the refcounted root and CDAPacket), the packet factory with its
// registry and allocator, the factory instance, and the per-packet statistics with the
// factory's statistics file. Compiled into both RemoteClient.dll and RemoteServer.dll, each
// with its own instance and statistics; neither links rpclocal.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "RPC/Packet.h"
#include "RPCWireStream.h"
#include "ServerChannelCodecs.h" // RPCServerBuildHardpointDictionary

#include <cstdio>
#include <map>
#include <new>

// Variables local to this file.
namespace {
// Raw lazy cache: Shutdown does not clear it or add another owning reference.
CPacketFactory* g_RemotePacketFactory = nullptr;
// A distinct private global in each Remote DLL, as in both retail images.
std::map<unsigned int, RPCWireStats> g_RemoteWireStats;
} // namespace

CRPCRefObject::~CRPCRefObject() {}

unsigned int CRPCRefObject::Release() {
    if (m_UsageCount != 0 && --m_UsageCount == 0) {
        delete this;
        return 0;
    }
    return m_UsageCount;
}

CDAPacket::CDAPacket(unsigned int inPacketID) : m_PacketID(inPacketID) {
    m_MarshalCursor = 0;
    m_MarshalError = 0;
    Field_0x08 = nullptr;
}

CDAPacket::~CDAPacket() {}

void CDAPacket::Dump(std::ostream& out) const {}

// RC 06b4e7b0 / RS 06bebec0.
unsigned int CDAPacket::Encode(unsigned char** bufferHolder, unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDAPacket::Decode(const unsigned char* buffer, unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    return stream.Finish(outLength, false);
}

// RS 06be12a0: access alone does not register any packet types or add a reference.
CPacketFactory* RPCGetRemotePacketFactory() {
    if (g_RemotePacketFactory == nullptr) {
        g_RemotePacketFactory = new (std::nothrow) CPacketFactory;
    }
    return g_RemotePacketFactory;
}

CPacketFactory::CPacketFactory() {
    // RS 06be1357: inside construction, as in retail: a throw unwinds the constructed m_Types
    // map, the refcounted base, then the new-expression's storage.
    RPCServerBuildHardpointDictionary();
}

CPacketFactory::~CPacketFactory() {
    for (std::map<unsigned int, PacketTypeInfo*>::iterator it = m_Types.begin(); it != m_Types.end(); ++it) {
        delete it->second;
    }
}

// RC 06b3b220, RS 06be14f0 (the same code): a find of the id (0x42 when it is in the map), a new
// 0x14-byte record with the factory field zeroed, the factory and the name assigned (no null test
// of the name), then the record stored through the map's operator[].
int CPacketFactory::RegisterType(unsigned int packetID, const char* name, PacketFactoryFn factory) {
    if (m_Types.find(packetID) != m_Types.end()) {
        return PACKET_REGISTER_DUPLICATE;
    }
    PacketTypeInfo* info = new PacketTypeInfo();
    info->factory = factory;
    info->name = name;
    m_Types[packetID] = info;
    return 0;
}

// RS 06be1750, the same body as rpclocal's FUN_06d96300 (src/Network/RPCLocal/Transport.cpp).
int CPacketFactory::Allocate(unsigned int channel, unsigned int opcode, CDAPacket** outPacket) {
    if (outPacket == nullptr) {
        return PACKET_ALLOCATE_NULL_OUT;
    }
    const unsigned int packetID = ((channel & 0xffff) << 16) | (opcode & 0xffff);
    std::map<unsigned int, PacketTypeInfo*>::const_iterator it = m_Types.find(packetID);
    if (it == m_Types.end()) {
        return PACKET_ALLOCATE_UNKNOWN_TYPE;
    }
    return it->second->factory(outPacket);
}

RPCWireStats* RPCFindRemoteWireStats(unsigned int packetID) {
    return &g_RemoteWireStats[packetID];
}

void CPacketFactory::DumpStats(const char* name) const {
    FILE* file = std::fopen(name, "w");
    if (file == nullptr) return;
    std::fprintf(file, "Packet Name,In Count,In Max Size,In Avg Size,In Total Bytes,Exec Time Total,Exec Time Avg,Out Count,Out Max Size,Out Avg Size,Out Total Bytes\n\n");
    for (std::map<unsigned int, PacketTypeInfo*>::const_iterator it = m_Types.begin();
        it != m_Types.end(); ++it) {
        RPCWireStats* stats = RPCFindRemoteWireStats(it->first);
        if (stats->encodedCount == 0 && stats->decodedCount == 0) continue;
        std::fprintf(file, "%s,", it->second->name.c_str());
        std::fprintf(file, "%u,%u,%u,%u,%f,%f,", stats->decodedCount,
            stats->decodedMaximum, stats->decodedAverage, stats->decodedBytes,
            stats->execTimeTotal, stats->execTimeAvg);
        std::fprintf(file, "%u,%u,%u,%u", stats->encodedCount,
            stats->encodedMaximum, stats->encodedAverage, stats->encodedBytes);
        std::fprintf(file, "\n");
    }
    std::fclose(file);
}
