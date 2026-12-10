// The wire stream's out-of-line helpers shared by the packets of the three channels.
// Compiled into both RemoteClient.dll and RemoteServer.dll.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "RPCWireStream.h"
#include "Common/FmtStr.h"
#include "Math/Math3D.h"
#include "Port/BitCast.h"

// Retail: 0x06b347e0
unsigned int RPCGetFlattenedFmtStrSize(const FmtStr& text) {
    unsigned int size = 6;
    for (const FmtStr::Val* node = text.GetHead(); node != nullptr; node = node->Next) {
        size += node->GetFlattenedSize();
    }
    return size;
}

bool RPCFlatFmtStrFits(const unsigned char* data, unsigned int size) {
    return data == nullptr || FmtStrFlatSize(data, size) != 0;
}

// Works on the caller's existing marshal state.
// Retail: 0x06bda4e0 (RemoteServer), 0x06b3a180 (RemoteClient)
unsigned int RPCWireEncodeCollisionGroups(RPCWireStream& stream,
    const std::list<CollisionGroupDesc>& groups) {
    const unsigned short count = (unsigned short)groups.size();
    if (!stream.Put(&count, 2)) return PACKET_ENCODE_OVERFLOW;
    if (count == 0)
        return 0;
    for (std::list<CollisionGroupDesc>::const_iterator it = groups.begin();
        it != groups.end(); ++it) {
        if (!stream.Put(&it->ID, 2)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutFloat(it->Health)) return PACKET_ENCODE_OVERFLOW;
    }
    return 0;
}

// Clears the list before it reads the count.
// Retail: 0x06bda590 (RemoteServer), 0x06b3a230 (RemoteClient)
unsigned int RPCWireDecodeCollisionGroups(CDAPacket& packet, RPCWireStream& stream,
    std::list<CollisionGroupDesc>& groups) {
    groups.clear();
    unsigned short count;
    if (!stream.Get(&count, 2)) return packet.MarshalError;
    for (unsigned int index = 0; index < count; ++index) {
        // The original appends a copy of two uninitialized stack values before the bounds
        // check; here the node is value-initialized.
        groups.emplace_back();
        CollisionGroupDesc& group = groups.back();
        if (!stream.Get(&group.ID, 2)) return packet.MarshalError;
        if (!stream.Get(&group.Health, 4)) return packet.MarshalError;
    }
    return 0;
}

bool RPCWirePutVector(RPCWireStream& stream, const Vector& value) {
    if (!stream.Reserve(12, PACKET_ENCODE_OVERFLOW)) return false;
    // An integer copy, no x87.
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
    // Shared by the encoders of the packets made of DWORD fields.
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
            // As in the original, the read pointer moves on before every field but the
            // last is stored; the last field is stored before the pointer moves.
            unsigned int value;
            if (!stream.Get(&value, 4)) return packet.MarshalError;
            *fields[index] = value;
        } else {
            if (!stream.Get(fields[index], 4)) return packet.MarshalError;
        }
    }
    return stream.Finish(outLength, false);
}

// Retail: 0x06bec240 (RemoteServer), 0x06b4eb30 (RemoteClient)
unsigned int RPCWireDecodeOwnedBlock(CDAPacket& packet, RPCWireStream& stream,
    unsigned int& blockSize, unsigned char*& data) {
    if (!stream.Get(&blockSize, 4)) return packet.MarshalError;
    // RemoteClient's original tests the room for the block without moving the cursor;
    // RemoteServer's allocates first. Here both test the room before allocating.
    if (!RPCWireFits(packet, blockSize)) {
        packet.MarshalError = PACKET_DECODE_OVERRUN;
        return packet.MarshalError;
    }
    data = static_cast<unsigned char*>(::operator new(blockSize, std::nothrow));
    // RemoteClient's null test (RemoteServer's original has none).
    if (data == nullptr) {
        blockSize = 0;
        return PACKET_NO_MEMORY; // MarshalError remains zero; each caller handles this return.
    }
    if (!stream.Reserve(blockSize, PACKET_DECODE_OVERRUN)) return packet.MarshalError;
    // A zero-size copy touches neither pointer (RemoteServer may get null from operator new(0));
    // allocation is still unconditional.
    if (blockSize != 0)
        std::memcpy(data, packet.MarshalBuffer(), blockSize);
    stream.CommitReadPointer(blockSize);
    return 0;
}
