// The wire stream's out-of-line helpers shared by the packets of the three channels.
// Compiled into both RemoteClient.dll and RemoteServer.dll.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "RPCWireStream.h"
#include "Common/FmtStr.h"
#include "Math/Math3D.h"
#include "Port/BitCast.h"

unsigned int RPCGetFlattenedFmtStrSize(const FmtStr& text) {
    unsigned int size = 6;
    for (const FmtStr::Val* node = text.m_Head; node != nullptr; node = node->m_Next) {
        size += node->GetFlattenedSize();
    }
    return size;
}

bool RPCFlatFmtStrFits(const unsigned char* data, unsigned int size) {
    return data == nullptr || FmtStrFlatSize(data, size) != 0;
}

// RC06b3a180 / RS06bda4e0: operate on the caller's existing marshal state.
unsigned int RPCWireEncodeCollisionGroups(RPCWireStream& stream,
    const std::list<CollisionGroupDesc>& groups) {
    const unsigned short count = (unsigned short)groups.size();
    if (!stream.Put(&count, 2)) return PACKET_ENCODE_OVERFLOW;
    if (count == 0)
        return 0;
    for (std::list<CollisionGroupDesc>::const_iterator it = groups.begin();
        it != groups.end(); ++it) {
        if (!stream.Put(&it->id, 2)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutFloat(it->health)) return PACKET_ENCODE_OVERFLOW;
    }
    return 0;
}

// RC06b3a230 / RS06bda590: clear before even checking the count prefix.
unsigned int RPCWireDecodeCollisionGroups(CDAPacket& packet, RPCWireStream& stream,
    std::list<CollisionGroupDesc>& groups) {
    groups.clear();
    unsigned short count;
    if (!stream.Get(&count, 2)) return packet.m_MarshalError;
    for (unsigned int index = 0; index < count; ++index) {
        // Native appends a copy of two uninitialized stack DWORDs before the bounds check;
        // the port value-initializes the node instead.
        groups.emplace_back();
        CollisionGroupDesc& group = groups.back();
        if (!stream.Get(&group.id, 2)) return packet.m_MarshalError;
        if (!stream.Get(&group.health, 4)) return packet.m_MarshalError;
    }
    return 0;
}

bool RPCWirePutVector(RPCWireStream& stream, const Vector& value) {
    if (!stream.Reserve(12, PACKET_ENCODE_OVERFLOW)) return false;
    // Integer copy (06b3a160), no x87.
    unsigned int bits[3];
    bits[0] = BitCast<unsigned int>(value.x);
    bits[1] = BitCast<unsigned int>(value.y);
    bits[2] = BitCast<unsigned int>(value.z);
    stream.PutReserved(bits, 12);
    return true;
}

unsigned int RPCWireEncodeDwords(CDAPacket& packet, const unsigned int* const* fields,
    unsigned int fieldCount, unsigned char** bufferHolder, unsigned int capacity,
    unsigned int* outLength) {
    // Shared by the DWORD-record encoders (e.g. CLIENT 0x2b RC06b3ada0, 0x37 RC06b559c0,
    // 0x2f RC06b59cb0).
    RPCWireStream stream(packet, bufferHolder, capacity);
    stream.PutHeader();
    for (unsigned int index = 0; index < fieldCount; ++index) {
        if (!stream.Put(fields[index], 4)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int RPCWireDecodeDwords(CDAPacket& packet, unsigned int* const* fields,
    unsigned int fieldCount, const unsigned char* buffer, unsigned int size,
    unsigned int* outLength) {
    RPCWireStream stream(packet, const_cast<unsigned char*>(buffer), size);
    for (unsigned int index = 0; index < fieldCount; ++index) {
        if (index + 1 < fieldCount) {
            // Native commits the moving pointer before storing every non-final
            // payload field; the final field is stored before pointer commit.
            unsigned int value;
            if (!stream.Get(&value, 4)) return packet.m_MarshalError;
            *fields[index] = value;
        } else {
            if (!stream.Get(fields[index], 4)) return packet.m_MarshalError;
        }
    }
    return stream.Finish(outLength, false);
}

unsigned int RPCWireDecodeOwnedBlock(CDAPacket& packet, RPCWireStream& stream,
    unsigned int& blockSize, unsigned char*& data) {
    if (!stream.Get(&blockSize, 4)) return packet.m_MarshalError;
    // RC preflights the block without committing the cursor; RS (06bec27a) allocates first in
    // retail. The port tests the room before allocating in both builds.
    if (!RPCWireFits(packet, blockSize)) {
        packet.m_MarshalError = PACKET_DECODE_OVERRUN;
        return packet.m_MarshalError;
    }
    data = static_cast<unsigned char*>(::operator new(blockSize, std::nothrow));
    // RC's null test (the RS copy has none).
    if (data == nullptr) {
        blockSize = 0;
        return PACKET_NO_MEMORY; // m_MarshalError remains zero; each caller handles this return.
    }
    if (!stream.Reserve(blockSize, PACKET_DECODE_OVERRUN)) return packet.m_MarshalError;
    // A zero-size copy touches neither pointer (RS may get null from operator new(0));
    // allocation is still unconditional.
    if (blockSize != 0)
        std::memcpy(data, packet.MarshalBuffer(), blockSize);
    stream.CommitReadPointer(blockSize);
    return 0;
}
