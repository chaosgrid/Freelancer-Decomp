// The equipment lists of the RPC packets: the owning handle of RPCEquipWireRecord pointers
// (RPC/EquipWireRecord.h) and the packet base shared by the packets that carry equipment lists.
//
// Retail: RemoteClient.dll and remoteserver.dll.

#pragma once

#include "RPC/Packet.h"
#include "RPC/EquipWireRecord.h"
#include <list>

class RPCWireStream;

// The 4-byte object retail allocates with operator new(4): it owns a list of records
// that is created on the first push_back (RC 06b3a820). Retail's list is VC6
// std::list<record*>; the port keeps its own std::list of the same record pointers.
// The destructor is RC 06b3a450 / RS 06bdc790 (every EH funclet runs it on a stack
// handle): free each record's hardpoint, then the record, then the list.
class RPCServerEquipHandle {
public:
    RPCServerEquipHandle() : m_Records(nullptr) {}
    ~RPCServerEquipHandle();
    RPCServerEquipHandle(const RPCServerEquipHandle&) = delete;
    RPCServerEquipHandle& operator=(const RPCServerEquipHandle&) = delete;
    // RC 06b3a820: create the list if absent (allocation failure drops the record),
    // then append.
    void PushBack(RPCEquipWireRecord* record);
    // RC 06b3a510 / RS 06bdc850: append a deep copy of every record of source.
    void AppendCopy(const RPCServerEquipHandle& source);
    std::list<RPCEquipWireRecord*>* m_Records;
};

// Common base of the equipment-list packets: vtable RC 06b6e0f4, dtor RC 06b4f860.
// +0x20 holds a pointer to the 4-byte handle, null until something is assigned.
class CServerEquipListPacketBase : public CDAPacket {
public:
    explicit CServerEquipListPacketBase(unsigned int packetTypeID)
        : CDAPacket(packetTypeID), m_Equipment(nullptr) {}
    ~CServerEquipListPacketBase() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // RC 06b3c510 (0x24) / 06b3c770 (0x25): allocate the handle if absent, then
    // append a deep copy of source.
    void AssignEquipment(const RPCServerEquipHandle& source);
    // RS 06bdc770 (0x24) / 06bdce60 (0x25): deep-copy the handle, if any, into dest.
    void ExtractEquipment(RPCServerEquipHandle* dest) const;
    RPCServerEquipHandle* m_Equipment; // +0x20
protected:
    // RC 06b4f8d0 / RS 06becfb0 and RC 06b4fb10 / RS 06bed1f0 (thiscall on the
    // packet, running on its marshal scratch).
    unsigned int EncodeEquipment(RPCWireStream& stream);
    unsigned int DecodeEquipment(RPCWireStream& stream);
};
