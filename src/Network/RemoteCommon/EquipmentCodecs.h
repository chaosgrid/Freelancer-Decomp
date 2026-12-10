// The equipment lists of the RPC packets: the owning handle of RPCEquipWireRecord pointers
// (RPC/EquipWireRecord.h) and the packet base shared by the packets that carry equipment lists.
//
// Retail: RemoteClient.dll and remoteserver.dll.

#pragma once

#include "RPC/Packet.h"
#include "RPC/EquipWireRecord.h"
#include <list>

class RPCWireStream;

// The 4-byte object the original allocates with operator new(4): it owns a list of records
// that is created on the first push_back. The original's list is a std::list<record*>;
// here it is a std::list of the same record pointers. The destructor frees each record's
// hardpoint, then the record, then the list.
class RPCServerEquipHandle {
public:
    RPCServerEquipHandle() : Records(nullptr) {}
    ~RPCServerEquipHandle();
    RPCServerEquipHandle(const RPCServerEquipHandle&) = delete;
    RPCServerEquipHandle& operator=(const RPCServerEquipHandle&) = delete;
    // Creates the list if absent (allocation failure drops the record), then appends.
    void PushBack(RPCEquipWireRecord* record);
    // Appends a deep copy of every record of source.
    void AppendCopy(const RPCServerEquipHandle& source);
    std::list<RPCEquipWireRecord*>* Records;
};

// Common base of the equipment-list packets. Equipment points to the handle, null until
// something is assigned.
class CServerEquipListPacketBase : public CDAPacket {
public:
    explicit CServerEquipListPacketBase(unsigned int packetTypeID)
        : CDAPacket(packetTypeID), Equipment(nullptr) {}
    ~CServerEquipListPacketBase() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // Allocates the handle if absent, then appends a deep copy of source.
    void AssignEquipment(const RPCServerEquipHandle& source);
    // Deep-copies the handle, if any, into dest.
    void ExtractEquipment(RPCServerEquipHandle* dest) const;
    RPCServerEquipHandle* Equipment;
protected:
    // Run on the packet's marshal state.
    unsigned int EncodeEquipment(RPCWireStream& stream);
    unsigned int DecodeEquipment(RPCWireStream& stream);
};
