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
#include "Common/Archetype.h" // Canonical CollisionGroupDesc.
#include <cstring>
#include <intrin.h> // __movsd/__movsb: native REP MOVS encode block copies.
#include <list>

struct FmtStr;
class Vector;

// Shared native implementation of the wire operations compiled into both remote
// DLLs. Only scalar wire fields are copied: STL object representations never enter
// the stream. RemoteClient 06b4e740 / RemoteServer 06bebe50 write the same header.
struct RPCWireStats {
    unsigned int encodedCount = 0;
    unsigned int decodedCount = 0;
    unsigned int encodedAverage = 0;
    unsigned int decodedAverage = 0;
    unsigned int encodedMaximum = 0;
    unsigned int decodedMaximum = 0;
    unsigned int encodedBytes = 0;
    unsigned int decodedBytes = 0;
    // Native initializes both doubles to zero; neither Remote DLL writes them.
    double execTimeTotal = 0.0;
    double execTimeAvg = 0.0;
};

RPCWireStats* RPCFindRemoteWireStats(unsigned int packetID);

// RemoteClient 06b5bf53..06b5bf89 and 06b5c021..06b5c05e.
inline void RPCWireRecord(unsigned int packetID, unsigned int length, bool encode) {
    RPCWireStats& stats = *RPCFindRemoteWireStats(packetID);
    if (encode) {
        ++stats.encodedCount;
        stats.encodedBytes += length;
        if (length > stats.encodedMaximum) stats.encodedMaximum = length;
        stats.encodedAverage = stats.encodedBytes / stats.encodedCount;
    } else {
        ++stats.decodedCount;
        stats.decodedBytes += length + 2;
        // Preserve retail's comparison: payload length is compared with maximum+2.
        if (length > stats.decodedMaximum + 2) stats.decodedMaximum = length + 2;
        stats.decodedAverage = stats.decodedBytes / stats.decodedCount;
    }
}

class RPCWireStream {
public:
    RPCWireStream(CDAPacket& inPacket, void* buffer, unsigned int capacity)
        : m_Packet(inPacket) {
        m_Packet.m_MarshalCursor = 0;
        m_Packet.m_MarshalLimit = capacity;
        m_Packet.SetMarshalBuffer(static_cast<unsigned char*>(buffer));
        m_Packet.m_MarshalError = 0;
    }

    // Encode entry, identical in every native Encode body (e.g. RC06b55430..06b5544e, RS06c03650..,
    // base RC06b4e7b0..06b4e7c8): m_MarshalLimit is stored BEFORE *bufferHolder is read, then
    // m_MarshalPtr, m_MarshalCursor=0 and m_MarshalError=0. Decode keeps the constructor above.
    RPCWireStream(CDAPacket& inPacket, unsigned char** bufferHolder, unsigned int capacity)
        : m_Packet(inPacket) {
        m_Packet.m_MarshalLimit = capacity;
        m_Packet.SetMarshalBuffer(*bufferHolder);
        m_Packet.m_MarshalCursor = 0;
        m_Packet.m_MarshalError = 0;
    }

    // Header helper has no capacity check in retail (06b4e740 / 06bebe50). It reads
    // m_PacketID, snapshots the destination once, writes the WORD, stores m_MarshalCursor=2 and
    // commits m_MarshalPtr=cached+2; its literal zero result is then stored to m_MarshalError by
    // every caller (e.g. RC06b55465/06b55467), LAST. The transport supplies room for
    // this fixed header before entering a codec.
    void PutHeader() {
        const unsigned short header = (unsigned short)(
            (m_Packet.m_PacketID & 0xfff) | (((m_Packet.m_PacketID >> 16) & 0xff) << 8));
        const unsigned int destination = m_Packet.m_MarshalPtr;
        std::memcpy(reinterpret_cast<void*>(destination), &header, sizeof(header));
        m_Packet.m_MarshalCursor = 2;
        m_Packet.m_MarshalPtr = destination + 2;
        m_Packet.m_MarshalError = 0;
    }

    // Native inline field write (e.g. RC06b55477..06b554b2): Advance, then snapshot the
    // destination, copy, and commit m_MarshalPtr=cached+width. The cursor is never restored.
    bool Put(const void* value, unsigned int width) {
        if (!Advance(width, PACKET_ENCODE_OVERFLOW)) return false;
        const unsigned int destination = m_Packet.m_MarshalPtr;
        if (width != 0) std::memcpy(reinterpret_cast<void*>(destination), value, width);
        m_Packet.m_MarshalPtr = destination + width;
        return true;
    }

    // PLAYER_TRADE may count a DWORD conditionally while physically accessing it
    // in both directions. These operations do not introduce a synthetic check.
    bool Reserve(unsigned int width, unsigned int error) { return Advance(width, error); }
    // Encode-only copy into a span reserved by a separate Reserve (e.g. SAVEGAME
    // RC06b55748..06b55772): snapshot the destination once, copy forward as native
    // REP MOVSD of width/4 DWORDs then REP MOVSB of width&3 bytes (exact even when
    // source and destination overlap), then commit m_MarshalPtr=cached+width. A zero width
    // performs no access.
    void PutReserved(const void* value, unsigned int width) {
        const unsigned int destination = m_Packet.m_MarshalPtr;
        const unsigned int dwordBytes = width & ~3u;
        __movsd(reinterpret_cast<unsigned long*>(destination),
            static_cast<const unsigned long*>(value), width >> 2);
        __movsb(reinterpret_cast<unsigned char*>(destination + dwordBytes),
            static_cast<const unsigned char*>(value) + dwordBytes, width & 3);
        m_Packet.m_MarshalPtr = destination + width;
    }

    // Variable-length encode block (e.g. COMMON11 RC06b65ed2..06b65f25): reserve,
    // then the cached REP copy and commit above. Fixed scalar fields use Put.
    bool PutBlock(const void* value, unsigned int width) {
        if (!Advance(width, PACKET_ENCODE_OVERFLOW)) return false;
        PutReserved(value, width);
        return true;
    }
    void PutUncounted(const void* value, unsigned int width) {
        std::memcpy(m_Packet.MarshalBuffer(), value, width);
        m_Packet.m_MarshalPtr += width;
    }
    void GetUncounted(void* value, unsigned int width) {
        std::memcpy(value, m_Packet.MarshalBuffer(), width);
        m_Packet.m_MarshalPtr += width;
    }

    // Retail encoders move the float through FLD/FSTP (SETHULLSTATUS 06b62d62/65,
    // 06bf8f42/45), whereas its decoder uses integer MOV (docs/deviations.md, "Float copies
    // through the x87 stack are plain assignments").
    bool PutFloat(const float& value) {
        if (!Advance(4, PACKET_ENCODE_OVERFLOW)) return false;
        const unsigned int cached = m_Packet.m_MarshalPtr;
        *reinterpret_cast<float*>(cached) = value;
        m_Packet.m_MarshalPtr = cached + 4;
        return true;
    }

    bool Get(void* value, unsigned int width) {
        if (!Advance(width, PACKET_DECODE_OVERRUN)) return false;
        if (width != 0) std::memcpy(value, m_Packet.MarshalBuffer(), width);
        m_Packet.m_MarshalPtr += width;
        return true;
    }

    // Some FIREWEAPON x87 branches commit the moving pointer only after FSTP;
    // others commit before it. Keep that ordering on an unmasked FP exception.
    bool GetBeforePointerCommit(void* value, unsigned int width) {
        if (!Advance(width, PACKET_DECODE_OVERRUN)) return false;
        std::memcpy(value, m_Packet.MarshalBuffer(), width);
        return true;
    }

    void CommitReadPointer(unsigned int width) { m_Packet.m_MarshalPtr += width; }

    unsigned int Finish(unsigned int* outLength, bool encode) {
        if (m_Packet.m_MarshalError != 0) return m_Packet.m_MarshalError;
        *outLength = m_Packet.m_MarshalCursor;
        RPCWireRecord(m_Packet.m_PacketID, m_Packet.m_MarshalCursor, encode);
        return 0;
    }

    // Native Encode success tail (RC trailer 06b4e790 / RS 06bebea0 is XOR EAX,EAX;
    // RET 0c, e.g. RC06b554b4..06b554d7): m_MarshalError = 0 unconditionally, then
    // *outLength = m_MarshalCursor, statistics, literal 0. Finish reads m_MarshalError only before
    // the outLength store, so outLength aliasing m_MarshalError still records and returns 0.
    unsigned int FinishEncodeSuccess(unsigned int* outLength) {
        m_Packet.m_MarshalError = 0;
        return Finish(outLength, true);
    }

private:
    // Retail adds the width to the cursor and compares the sum with the limit (RS 06bec249 ADD,
    // 06bec24f CMP, 06bec25a JBE); a width that carries past 2^32 wraps the sum below the limit
    // and passes. The port also fails a sum that wraps. The cursor advances as in retail.
    bool Advance(unsigned int width, unsigned int error) {
        const unsigned int cursor = m_Packet.m_MarshalCursor + width;
        if (cursor < width || cursor > m_Packet.m_MarshalLimit) m_Packet.m_MarshalError = error;
        m_Packet.m_MarshalCursor = cursor;
        return m_Packet.m_MarshalError == 0;
    }

    CDAPacket& m_Packet;
};

// The body test the RC decoders make before they allocate a block, without moving the cursor
// (e.g. RC 06b66006..06b66010: ADD cursor, size; CMP limit; JBE). Retail adds the size to the
// cursor, which a size near 2^32 wraps past the test; the port compares the size with the
// room left. Callers have just read a field successfully, so the cursor is inside the block.
inline bool RPCWireFits(const CDAPacket& packet, unsigned int size) {
    return packet.m_MarshalCursor <= packet.m_MarshalLimit &&
        size <= packet.m_MarshalLimit - packet.m_MarshalCursor;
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
// True when FmtStr::unflatten reads only inside size bytes at data (FmtStrFlatSize); a null
// data is true (unflatten reads nothing then).
bool RPCFlatFmtStrFits(const unsigned char* data, unsigned int size);
unsigned int RPCWireEncodeCollisionGroups(RPCWireStream& stream,
    const std::list<CollisionGroupDesc>& groups);
unsigned int RPCWireDecodeCollisionGroups(CDAPacket& packet, RPCWireStream& stream,
    std::list<CollisionGroupDesc>& groups);
bool RPCWirePutVector(RPCWireStream& stream, const Vector& value);

template<typename T>
inline unsigned int RPCWireEncodeScalar(CDAPacket& packet, const T& value,
    unsigned char** bufferHolder, unsigned int capacity, unsigned int* outLength) {
    // RC06b55430 / RS06c03650 (CLIENT04 and the other integer scalars): a failed
    // reservation returns literal 0x16 without rewriting the sticky m_MarshalError.
    RPCWireStream stream(packet, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&value, sizeof(T))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

template<>
inline unsigned int RPCWireEncodeScalar<float>(CDAPacket& packet, const float& value,
    unsigned char** bufferHolder, unsigned int capacity, unsigned int* outLength) {
    // RC06b5aa00 / RS06c07a90 (REQHULLSTATUS): FLD/FSTP into the cached destination.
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
        if (zeroInitialValue) m_Value = T();
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        return RPCWireEncodeScalar(*this, m_Value, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        return RPCWireDecodeScalar(*this, m_Value, buffer, size, outLength);
    }
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CScalarPacket>(outPacket);
    }
    T m_Value;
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
    // TODO: recover semantic names; the native DWORD fields and order are proven.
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
    // TODO: recover semantic names; no inferred equipment/ship struct is blitted.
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
    // TODO: recover semantic names of the native record fields.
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
