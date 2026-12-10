// The wire stream of the two remote DLLs: RPCWireStream, which reads and writes the fields of a
// packet in its marshal buffer, the per-packet statistics it records, the stream helpers shared
// by the packets of the three channels (RPCWire*), and the packet templates of fixed scalar fields
// that every channel instantiates.
//
// Only scalar wire fields are copied; STL object representations never enter the stream.
//
// Retail: RemoteClient.dll and remoteserver.dll.

#pragma once

#include "RPC/Packet.h"
#include "Common/Archetype.h"
#include <cstring>
#include <intrin.h> // __movsd, __movsb (PutReserved)
#include <list>

struct FmtStr;
class Vector;

// The per-packet statistics of the encoded and decoded packets, written to the factory's
// statistics file.
struct RPCWireStats {
    unsigned int EncodedCount = 0;
    unsigned int DecodedCount = 0;
    unsigned int EncodedAverage = 0;
    unsigned int DecodedAverage = 0;
    unsigned int EncodedMaximum = 0;
    unsigned int DecodedMaximum = 0;
    unsigned int EncodedBytes = 0;
    unsigned int DecodedBytes = 0;
    // Both doubles start at zero; nothing writes them.
    double ExecTimeTotal = 0.0;
    double ExecTimeAvg = 0.0;
};

RPCWireStats* RPCFindRemoteWireStats(unsigned int packetID);

inline void RPCWireRecord(unsigned int packetID, unsigned int length, bool encode) {
    RPCWireStats& stats = *RPCFindRemoteWireStats(packetID);
    if (encode) {
        ++stats.EncodedCount;
        stats.EncodedBytes += length;
        if (length > stats.EncodedMaximum) stats.EncodedMaximum = length;
        stats.EncodedAverage = stats.EncodedBytes / stats.EncodedCount;
    } else {
        ++stats.DecodedCount;
        stats.DecodedBytes += length + 2;
        // As in the original, the payload length is compared with the maximum plus 2.
        if (length > stats.DecodedMaximum + 2) stats.DecodedMaximum = length + 2;
        stats.DecodedAverage = stats.DecodedBytes / stats.DecodedCount;
    }
}

class RPCWireStream {
public:
    RPCWireStream(CDAPacket& inPacket, void* buffer, unsigned int capacity)
        : m_Packet(inPacket) {
        m_Packet.MarshalCursor = 0;
        m_Packet.MarshalLimit = capacity;
        m_Packet.SetMarshalBuffer(static_cast<unsigned char*>(buffer));
        m_Packet.MarshalError = 0;
    }

    // The encode entry, the same in every Encode: MarshalLimit is stored before *bufferHolder
    // is read, then the marshal buffer, MarshalCursor = 0 and MarshalError = 0. Decode uses the
    // constructor above.
    RPCWireStream(CDAPacket& inPacket, unsigned char** bufferHolder, unsigned int capacity)
        : m_Packet(inPacket) {
        m_Packet.MarshalLimit = capacity;
        m_Packet.SetMarshalBuffer(*bufferHolder);
        m_Packet.MarshalCursor = 0;
        m_Packet.MarshalError = 0;
    }

    // Writes the two-byte header with no capacity check: reads PacketID, takes the destination
    // once, writes the word, sets MarshalCursor to 2 and moves MarshalPtr past the word, then
    // clears MarshalError last, as every original caller does. The transport supplies room for
    // this fixed header before it calls a codec.
    void PutHeader() {
        const unsigned short header = (unsigned short)(
            (m_Packet.PacketID & 0xfff) | (((m_Packet.PacketID >> 16) & 0xff) << 8));
        const unsigned int destination = m_Packet.MarshalPtr;
        std::memcpy(reinterpret_cast<void*>(destination), &header, sizeof(header));
        m_Packet.MarshalCursor = 2;
        m_Packet.MarshalPtr = destination + 2;
        m_Packet.MarshalError = 0;
    }

    // A field write: Advance, then take the destination once, copy, and move MarshalPtr past the
    // field. The cursor is never restored.
    bool Put(const void* value, unsigned int width) {
        if (!Advance(width, PACKET_ENCODE_OVERFLOW)) return false;
        const unsigned int destination = m_Packet.MarshalPtr;
        if (width != 0) std::memcpy(reinterpret_cast<void*>(destination), value, width);
        m_Packet.MarshalPtr = destination + width;
        return true;
    }

    // PLAYER_TRADE may count a DWORD conditionally while physically accessing it
    // in both directions. These operations do not introduce a synthetic check.
    bool Reserve(unsigned int width, unsigned int error) { return Advance(width, error); }
    // Encode-only copy into a span reserved by a separate Reserve (e.g. SAVEGAME): take the
    // destination once, copy forward width/4 DWORDs then width&3 bytes as string moves (exact
    // even when source and destination overlap), then move MarshalPtr past the span. A zero
    // width performs no access.
    void PutReserved(const void* value, unsigned int width) {
        const unsigned int destination = m_Packet.MarshalPtr;
        const unsigned int dwordBytes = width & ~3u;
        __movsd(reinterpret_cast<unsigned long*>(destination),
            static_cast<const unsigned long*>(value), width >> 2);
        __movsb(reinterpret_cast<unsigned char*>(destination + dwordBytes),
            static_cast<const unsigned char*>(value) + dwordBytes, width & 3);
        m_Packet.MarshalPtr = destination + width;
    }

    // Variable-length encode block: reserve, then the copy of PutReserved. Fixed scalar fields
    // use Put.
    bool PutBlock(const void* value, unsigned int width) {
        if (!Advance(width, PACKET_ENCODE_OVERFLOW)) return false;
        PutReserved(value, width);
        return true;
    }
    void PutUncounted(const void* value, unsigned int width) {
        std::memcpy(m_Packet.MarshalBuffer(), value, width);
        m_Packet.MarshalPtr += width;
    }
    void GetUncounted(void* value, unsigned int width) {
        std::memcpy(value, m_Packet.MarshalBuffer(), width);
        m_Packet.MarshalPtr += width;
    }

    // The original encoders move the float through the x87 stack, the decoders copy it as an
    // integer (docs/deviations.md, "Float copies through the x87 stack are plain assignments").
    bool PutFloat(const float& value) {
        if (!Advance(4, PACKET_ENCODE_OVERFLOW)) return false;
        const unsigned int cached = m_Packet.MarshalPtr;
        *reinterpret_cast<float*>(cached) = value;
        m_Packet.MarshalPtr = cached + 4;
        return true;
    }

    bool Get(void* value, unsigned int width) {
        if (!Advance(width, PACKET_DECODE_OVERRUN)) return false;
        if (width != 0) std::memcpy(value, m_Packet.MarshalBuffer(), width);
        m_Packet.MarshalPtr += width;
        return true;
    }

    // Some FIREWEAPON fields move the read pointer only after the x87 store, others before it;
    // this keeps that order for an unmasked floating-point exception.
    bool GetBeforePointerCommit(void* value, unsigned int width) {
        if (!Advance(width, PACKET_DECODE_OVERRUN)) return false;
        std::memcpy(value, m_Packet.MarshalBuffer(), width);
        return true;
    }

    void CommitReadPointer(unsigned int width) { m_Packet.MarshalPtr += width; }

    unsigned int Finish(unsigned int* outLength, bool encode) {
        if (m_Packet.MarshalError != 0) return m_Packet.MarshalError;
        *outLength = m_Packet.MarshalCursor;
        RPCWireRecord(m_Packet.PacketID, m_Packet.MarshalCursor, encode);
        return 0;
    }

    // The encode success tail: MarshalError = 0 unconditionally, then
    // *outLength = MarshalCursor, the statistics, and 0. Finish reads MarshalError only before
    // the outLength store, so an outLength that aliases MarshalError still records and returns 0.
    unsigned int FinishEncodeSuccess(unsigned int* outLength) {
        m_Packet.MarshalError = 0;
        return Finish(outLength, true);
    }

private:
    // The original adds the width to the cursor and compares the sum with the limit; a width
    // that carries past 2^32 wraps the sum below the limit and passes. Here a sum that wraps
    // also fails. The cursor advances as in the original.
    bool Advance(unsigned int width, unsigned int error) {
        const unsigned int cursor = m_Packet.MarshalCursor + width;
        if (cursor < width || cursor > m_Packet.MarshalLimit) m_Packet.MarshalError = error;
        m_Packet.MarshalCursor = cursor;
        return m_Packet.MarshalError == 0;
    }

    CDAPacket& m_Packet;
};

// The body test the RemoteClient decoders make before they allocate a block, without moving the
// cursor. The original adds the size to the cursor, which a size near 2^32 wraps past the test;
// here the size is compared with the room left. Callers have just read a field successfully, so
// the cursor is inside the block.
inline bool RPCWireFits(const CDAPacket& packet, unsigned int size) {
    return packet.MarshalCursor <= packet.MarshalLimit &&
        size <= packet.MarshalLimit - packet.MarshalCursor;
}

// Stock hardpoint names are at most 30 characters (measured over every loadout, shiparch and
// equipment string of the stock DATA); the receivers intern each wire hardpoint for the life
// of the process (StringAlloc). The decoders fail a hardpoint block above this size.
const unsigned int RPC_HARDPOINT_MAX_SIZE = 0x100;

// The caller has already initialized stream for packet. These helpers never
// reset marshal state; error handling and ownership remain with each caller.
unsigned int RPCWireDecodeOwnedBlock(CDAPacket& packet, RPCWireStream& stream,
    unsigned int& blockSize, unsigned char*& data);
unsigned int RPCGetFlattenedFmtStrSize(const FmtStr& text);
// True when FmtStr::Unflatten reads only inside size bytes at data (FmtStrFlatSize); a null
// data is true (Unflatten reads nothing then).
bool RPCFlatFmtStrFits(const unsigned char* data, unsigned int size);
unsigned int RPCWireEncodeCollisionGroups(RPCWireStream& stream,
    const std::list<CollisionGroupDesc>& groups);
unsigned int RPCWireDecodeCollisionGroups(CDAPacket& packet, RPCWireStream& stream,
    std::list<CollisionGroupDesc>& groups);
bool RPCWirePutVector(RPCWireStream& stream, const Vector& value);

template<typename T>
inline unsigned int RPCWireEncodeScalar(CDAPacket& packet, const T& value,
    unsigned char** bufferHolder, unsigned int capacity, unsigned int* outLength) {
    // A failed reservation returns PACKET_ENCODE_OVERFLOW without rewriting the sticky
    // MarshalError.
    RPCWireStream stream(packet, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&value, sizeof(T))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

template<>
inline unsigned int RPCWireEncodeScalar<float>(CDAPacket& packet, const float& value,
    unsigned char** bufferHolder, unsigned int capacity, unsigned int* outLength) {
    // REQHULLSTATUS: the float goes through the x87 stack into the destination.
    RPCWireStream stream(packet, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.PutFloat(value)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

template<typename T>
inline unsigned int RPCWireDecodeScalar(CDAPacket& packet, T& value,
    const unsigned char* buffer, unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(packet, const_cast<unsigned char*>(buffer), size);
    stream.Get(&value, sizeof(T));
    return stream.Finish(outLength, false);
}

// The two remote DLLs instantiate these same native classes. Scalar payloads
// deliberately have no STL layout or packet-relative container representation.
template<unsigned int id, typename T, bool zeroInitialValue = true>
class CScalarPacket : public CDAPacket {
public:
    CScalarPacket() : CDAPacket(id) {
        if (zeroInitialValue) Value = T();
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        return RPCWireEncodeScalar(*this, Value, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        return RPCWireDecodeScalar(*this, Value, buffer, size, outLength);
    }
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CScalarPacket>(outPacket);
    }
    T Value;
};

// Each field has its own cursor reservation and can be committed before a later
// field fails. Pointer lists describe native scalar fields, never object layout.
unsigned int RPCWireEncodeDwords(CDAPacket& packet, const unsigned int* const* fields,
    unsigned int fieldCount, unsigned char** bufferHolder, unsigned int capacity,
    unsigned int* outLength);
unsigned int RPCWireDecodeDwords(CDAPacket& packet, unsigned int* const* fields,
    unsigned int fieldCount, const unsigned char* buffer, unsigned int size,
    unsigned int* outLength);

template<unsigned int id, bool zeroFields = false>
class CDwordPairPacket : public CDAPacket {
public:
    CDwordPairPacket() : CDAPacket(id) {
        if (zeroFields) { Field_0x00 = 0; Field_0x04 = 0; }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        const unsigned int* fields[2] = { &Field_0x00, &Field_0x04 };
        return RPCWireEncodeDwords(*this, fields, 2u, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        unsigned int* fields[2] = { &Field_0x00, &Field_0x04 };
        return RPCWireDecodeDwords(*this, fields, 2u, buffer, size, outLength);
    }
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CDwordPairPacket>(outPacket);
    }
    // The meaning of the fields depends on the packet id; their names are not known.
    unsigned int Field_0x00;
    unsigned int Field_0x04;
};

template<unsigned int id, bool zeroFields = false>
class CDwordTriplePacket : public CDAPacket {
public:
    CDwordTriplePacket() : CDAPacket(id) {
        if (zeroFields) { Field_0x00 = 0; Field_0x04 = 0; Field_0x08 = 0; }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        const unsigned int* fields[3] = { &Field_0x00, &Field_0x04, &Field_0x08 };
        return RPCWireEncodeDwords(*this, fields, 3u, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        unsigned int* fields[3] = { &Field_0x00, &Field_0x04, &Field_0x08 };
        return RPCWireDecodeDwords(*this, fields, 3u, buffer, size, outLength);
    }
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CDwordTriplePacket>(outPacket);
    }
    // The meaning of the fields depends on the packet id; their names are not known.
    unsigned int Field_0x00;
    unsigned int Field_0x04;
    unsigned int Field_0x08;
};

template<unsigned int id>
class CDwordQuadPacket : public CDAPacket {
public:
    CDwordQuadPacket() : CDAPacket(id) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        const unsigned int* fields[4] = { &Field_0x00, &Field_0x04, &Field_0x08, &Field_0x0c };
        return RPCWireEncodeDwords(*this, fields, 4u, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        unsigned int* fields[4] = { &Field_0x00, &Field_0x04, &Field_0x08, &Field_0x0c };
        return RPCWireDecodeDwords(*this, fields, 4u, buffer, size, outLength);
    }
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CDwordQuadPacket>(outPacket);
    }
    // The meaning of the fields depends on the packet id; their names are not known.
    unsigned int Field_0x00;
    unsigned int Field_0x04;
    unsigned int Field_0x08;
    unsigned int Field_0x0c;
};

template<unsigned int id>
class CEmptyPacket : public CDAPacket {
public:
    CEmptyPacket() : CDAPacket(id) {}
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CEmptyPacket>(outPacket);
    }
};
