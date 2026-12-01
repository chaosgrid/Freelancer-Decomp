// The equipment wire records of the RPC packets: RPCServerEquipRecord, the owning equipment
// handle and the packet base shared by the packets that carry equipment lists.
//
// One record is allocated with operator new(0x18) in every producer; its member order is the
// record's, not the wire's.
//
// Retail: RemoteClient.dll and remoteserver.dll.

#pragma once

#include "../include/rpc_packet.h"
#include <list>

class CRPCWireStream;

// One equipment wire record, operator new(0x18) in every producer (RC 06b38210,
// 06b3a510, 06b4fb10). Member order is the record's, not the wire's.
struct RPCServerEquipRecord {
    unsigned int archID;          // +0x00 EquipDesc +0x04
    int count;                    // +0x04 EquipDesc +0x14
    float health;                 // +0x08 EquipDesc +0x10
    unsigned short id;            // +0x0c EquipDesc +0x02
    unsigned char equipped;      // +0x0e EquipDesc +0x0c, raw byte
    unsigned char mission;       // +0x0f EquipDesc::bMission
    unsigned short hardpointSize; // +0x10 strlen + 1; 0 for the internal cargo bay
    char* hardpoint;              // +0x14 operator new(hardpointSize)
};

// The 4-byte object retail allocates with operator new(4): it owns a list of records
// that is created on the first push_back (RC 06b3a820). Retail's list is VC6
// std::list<record*>; the port keeps its own std::list of the same record pointers.
// The destructor is RC 06b3a450 / RS 06bdc790 (every EH funclet runs it on a stack
// handle): free each record's hardpoint, then the record, then the list.
class CRPCServerEquipHandle {
public:
    CRPCServerEquipHandle() : m_Records(nullptr) {}
    ~CRPCServerEquipHandle();
    CRPCServerEquipHandle(const CRPCServerEquipHandle&) = delete;
    CRPCServerEquipHandle& operator=(const CRPCServerEquipHandle&) = delete;
    // RC 06b3a820: create the list if absent (allocation failure drops the record),
    // then append.
    void PushBack(RPCServerEquipRecord* record);
    // RC 06b3a510 / RS 06bdc850: append a deep copy of every record of source.
    void AppendCopy(const CRPCServerEquipHandle& source);
    std::list<RPCServerEquipRecord*>* m_Records;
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
    void AssignEquipment(const CRPCServerEquipHandle& source);
    // RS 06bdc770 (0x24) / 06bdce60 (0x25): deep-copy the handle, if any, into dest.
    void ExtractEquipment(CRPCServerEquipHandle* dest) const;
    CRPCServerEquipHandle* m_Equipment; // +0x20
protected:
    // RC 06b4f8d0 / RS 06becfb0 and RC 06b4fb10 / RS 06bed1f0 (thiscall on the
    // packet, running on its marshal scratch).
    unsigned int EncodeEquipment(CRPCWireStream& stream);
    unsigned int DecodeEquipment(CRPCWireStream& stream);
};
