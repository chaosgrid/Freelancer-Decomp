// The packet base classes (the refcounted root and CDAPacket), the packet factory with its
// registry and allocator, the factory instance, and the per-packet statistics with the
// factory's statistics file. Compiled into both RemoteClient.dll and RemoteServer.dll, each
// with its own instance and statistics; neither links rpclocal.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "RPC/Packet.h"
#include "RPCWireStream.h"
#include "ServerChannelCodecs.h"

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
    if (UsageCount != 0 && --UsageCount == 0) {
        delete this;
        return 0;
    }
    return UsageCount;
}

CDAPacket::CDAPacket(unsigned int inPacketID) : PacketID(inPacketID) {
    MarshalCursor = 0;
    MarshalError = 0;
    Field_0x08 = nullptr;
}

CDAPacket::~CDAPacket() {}

void CDAPacket::Dump(std::ostream& out) const {}

// Retail: 0x06bebec0 (RemoteServer), 0x06b4e7b0 (RemoteClient)
unsigned int CDAPacket::Encode(unsigned char** bufferHolder, unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDAPacket::Decode(const unsigned char* buffer, unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    return stream.Finish(outLength, false);
}

// Access alone does not register any packet types or add a reference.
// Retail: 0x06be12a0
CPacketFactory* RPCGetRemotePacketFactory() {
    if (g_RemotePacketFactory == nullptr) {
        g_RemotePacketFactory = new (std::nothrow) CPacketFactory;
    }
    return g_RemotePacketFactory;
}

CPacketFactory::CPacketFactory() {
    // Inside construction, as in the original: a throw unwinds the constructed m_Types map,
    // the refcounted base, then the new-expression's storage.
    RPCServerBuildHardpointDictionary();
}

CPacketFactory::~CPacketFactory() {
    for (std::map<unsigned int, PacketTypeInfo*>::iterator it = m_Types.begin(); it != m_Types.end(); ++it) {
        delete it->second;
    }
}

// Finds the id first (PACKET_REGISTER_DUPLICATE when it is in the map), then stores a new record
// with the factory and the name (the name is not tested for null) through the map's operator[].
// Retail: 0x06be14f0 (RemoteServer), 0x06b3b220 (RemoteClient)
int CPacketFactory::RegisterType(unsigned int packetID, const char* name, PacketFactoryFn factory) {
    if (m_Types.find(packetID) != m_Types.end()) {
        return PACKET_REGISTER_DUPLICATE;
    }
    PacketTypeInfo* info = new PacketTypeInfo();
    info->Factory = factory;
    info->Name = name;
    m_Types[packetID] = info;
    return 0;
}

// The same body as rpclocal's packet allocator (src/Network/RPCLocal/Transport.cpp).
// Retail: 0x06be1750
int CPacketFactory::Allocate(unsigned int channel, unsigned int opcode, CDAPacket** outPacket) {
    if (outPacket == nullptr) {
        return PACKET_ALLOCATE_NULL_OUT;
    }
    const unsigned int packetID = ((channel & 0xffff) << 16) | (opcode & 0xffff);
    std::map<unsigned int, PacketTypeInfo*>::const_iterator it = m_Types.find(packetID);
    if (it == m_Types.end()) {
        return PACKET_ALLOCATE_UNKNOWN_TYPE;
    }
    return it->second->Factory(outPacket);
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
        if (stats->EncodedCount == 0 && stats->DecodedCount == 0) continue;
        std::fprintf(file, "%s,", it->second->Name.c_str());
        std::fprintf(file, "%u,%u,%u,%u,%f,%f,", stats->DecodedCount,
            stats->DecodedMaximum, stats->DecodedAverage, stats->DecodedBytes,
            stats->ExecTimeTotal, stats->ExecTimeAvg);
        std::fprintf(file, "%u,%u,%u,%u", stats->EncodedCount,
            stats->EncodedMaximum, stats->EncodedAverage, stats->EncodedBytes);
        std::fprintf(file, "\n");
    }
    std::fclose(file);
}
