// The wire codecs of the common and client packet types, and the
// packet factory's per-packet statistics. Compiled into both RemoteClient.dll and RemoteServer.dll.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "remote_packet_codecs.h"
#include "common_misc.h" // SinglePlayer selects retail's two FIREWEAPON formats.
#include "common_net.h" // PLAYER_TRADE counts its trailer by IsMPServer direction.
#include "common_text.h" // Canonical FmtStr::Val size calculation.

#include <cfloat>
#include <cwchar>
#include <cstdio>
#include <ostream>

namespace {
// A distinct private global in each Remote DLL, as in both retail images.
std::map<unsigned int, RPCWireStats> g_RemoteWireStats;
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

CSaveGamePacket::CSaveGamePacket()
    : CDAPacket(FLPACKET_CLIENT_SAVEGAME), m_Description(nullptr), m_DescriptionCount(0) {
    // Native writes only m_CharacterID.Buffer[0] (RC 06b48810); canonical CHARACTER_ID also
    // initializes its unused tail. Retail leaves m_Description and its count as the heap block
    // held them, and a count of 0 on the wire never writes them before the destructor frees
    // m_Description (RC 06b55660); the port starts both at zero.
}

CSaveGamePacket::~CSaveGamePacket() {
    if (m_Description != nullptr) ::operator delete(m_Description);
}

void CSaveGamePacket::CopyDescription(const wchar_t* source, unsigned int count) {
    if (count == 0 || source == nullptr) return;
    const unsigned int byteCount = count * 2u;
    m_Description = static_cast<wchar_t*>(::operator new(byteCount, std::nothrow));
    if (byteCount != 0) std::memcpy(m_Description, source, byteCount);
    m_DescriptionCount = count;
}

unsigned int CSaveGamePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b55690 / RS06be3920.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_DescriptionCount, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (m_DescriptionCount != 0) {
        const unsigned int byteCount = m_DescriptionCount * 2u;
        if (!stream.Reserve(byteCount, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
        stream.PutReserved(m_Description, byteCount);
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CSaveGamePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned int count;
    if (!stream.Get(&count, 4u)) return m_MarshalError;
    m_DescriptionCount = count;
    if (m_DescriptionCount != 0) {
        // Retail doubles the count with no bound (RC 06b55862); a count of 0x80000000 or more
        // wraps the byte count, which then passes the room test with a short block. The port
        // fails such a count.
        if (m_DescriptionCount > 0x7fffffffu) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        const unsigned int byteCount = m_DescriptionCount * 2u;
        // RC preflights without committing cursor and returns 5 on a failed allocation; RS
        // allocates before bounds and has no null test in retail. The port follows RC.
        if (!RPCWireFits(*this, byteCount)) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        m_Description = static_cast<wchar_t*>(::operator new(byteCount, std::nothrow));
        if (m_Description == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(m_Description, byteCount)) return m_MarshalError;
    }
    return stream.Finish(outLength, false);
}

CTradeResponsePacket::CTradeResponsePacket()
    : CDAPacket(FLPACKET_CLIENT_TRADERESPONSE), m_DataSize(0), m_Data(nullptr) {}

CTradeResponsePacket::~CTradeResponsePacket() {
    // Retail frees m_Data without a null test and then clears the pointer (RC 06b544a0,
    // RS 06be35f0).
    ::operator delete(m_Data);
    m_Data = nullptr;
}

void CTradeResponsePacket::CopyData(const unsigned char* source, unsigned int size) {
    m_Data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
    if (size != 0) std::memcpy(m_Data, source, size);
    m_DataSize = size;
}

unsigned int CTradeResponsePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b54510 / RS06be3660.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_DataSize, 4u)) return PACKET_ENCODE_OVERFLOW;
    // Retail sends the pointer DWORD (+0x24) itself, not the pointed-to buffer's bytes.
    if (!stream.Put(&m_Data, 4u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CTradeResponsePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // RC 06b54630 reads m_DataSize bytes into a fresh block (no null test in retail). The RS copy
    // reads one DWORD over the fresh block's pointer, as the encoder writes it.
    unsigned int count;
    if (!stream.Get(&count, 4u)) return m_MarshalError;
    m_DataSize = count;
    if (!RPCWireFits(*this, m_DataSize)) {
        m_MarshalError = PACKET_DECODE_OVERRUN;
        return m_MarshalError;
    }
    m_Data = static_cast<unsigned char*>(::operator new(m_DataSize, std::nothrow));
    if (m_Data == nullptr) return PACKET_NO_MEMORY;
    if (!stream.Get(m_Data, m_DataSize)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

void CConnectResponsePacket::Dump(std::ostream& out) const {
    out << "   Client ID: " << m_Value << "\n";
}

void CLoginResponsePacket::Dump(std::ostream& out) const {
    // Retail selects the unsigned-character inserter, not a decimal integer.
    out << "   Result   : " << m_Value << "\n";
}

unsigned int CMissionResponsePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b54220 / RS06c02750.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_OfferID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_OfferKind, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Accepted, 1u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CMissionResponsePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned int wireOfferID;
    if (!stream.Get(&wireOfferID, 4u)) return m_MarshalError;
    m_OfferID = wireOfferID;
    unsigned long wireOfferKind;
    if (!stream.Get(&wireOfferKind, 4u)) return m_MarshalError;
    m_OfferKind = wireOfferKind;
    if (!stream.Get(&m_Accepted, 1u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int RPCGetFlattenedFmtStrSize(const FmtStr& text) {
    unsigned int size = 6u;
    for (const FmtStr::Val* node = text.Head; node != nullptr; node = node->Next) {
        size += node->get_flattened_size();
    }
    return size;
}

bool RPCFlatFmtStrFits(const unsigned char* data, unsigned int size) {
    return data == nullptr || FmtStrFlatSize(data, size) != 0;
}

// RC06b3a180 / RS06bda4e0: operate on the caller's existing marshal state.
unsigned int RPCWireEncodeCollisionGroups(CRPCWireStream& stream,
    const std::list<CollisionGroupDesc>& groups) {
    const unsigned short count = static_cast<unsigned short>(groups.size());
    if (!stream.Put(&count, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (count != 0) {
        for (std::list<CollisionGroupDesc>::const_iterator it = groups.begin();
            it != groups.end(); ++it) {
            if (!stream.Put(&it->Id, 2u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.PutFloat(it->Health)) return PACKET_ENCODE_OVERFLOW;
        }
    }
    return 0;
}

// RC06b3a230 / RS06bda590: clear before even checking the count prefix.
unsigned int RPCWireDecodeCollisionGroups(CDAPacket& packet, CRPCWireStream& stream,
    std::list<CollisionGroupDesc>& groups) {
    groups.clear();
    unsigned short count;
    if (!stream.Get(&count, 2u)) return packet.m_MarshalError;
    for (unsigned int index = 0; index < count; ++index) {
        // Native appends a copy of two uninitialized stack DWORDs before the bounds check;
        // the port value-initializes the node instead.
        groups.emplace_back();
        CollisionGroupDesc& group = groups.back();
        if (!stream.Get(&group.Id, 2u)) return packet.m_MarshalError;
        if (!stream.Get(&group.Health, 4u)) return packet.m_MarshalError;
    }
    return 0;
}

namespace {
template<typename T>
bool RPCWireGetThenStore(CRPCWireStream& stream, T& field) {
    T value;
    if (!stream.Get(&value, sizeof(T))) return false;
    field = value;
    return true;
}

bool RPCWirePutVector(CRPCWireStream& stream, const Vector& value) {
    if (!stream.Reserve(12u, PACKET_ENCODE_OVERFLOW)) return false;
    // Integer copy (06b3a160), no x87.
    unsigned int bits[3];
    std::memcpy(&bits[0], &value.x, 4u);
    std::memcpy(&bits[1], &value.y, 4u);
    std::memcpy(&bits[2], &value.z, 4u);
    stream.PutReserved(bits, 12u);
    return true;
}

bool RPCWireGetVector(CDAPacket& packet, CRPCWireStream& stream, Vector& value) {
    if (!stream.Reserve(12u, PACKET_DECODE_OVERRUN)) return false;
    // RC06b3a160 / RS06bda4c0: integer moves, no x87.
    std::memcpy(&value.x, packet.MarshalBuffer(), 4u);
    std::memcpy(&value.y, packet.MarshalBuffer() + 4u, 4u);
    std::memcpy(&value.z, packet.MarshalBuffer() + 8u, 4u);
    stream.CommitReadPointer(12u);
    return true;
}
}

unsigned int CRequestCollisionGroupsPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b5a830 / RS06c078c0: a nonzero helper result is returned unchanged.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned int result = RPCWireEncodeCollisionGroups(stream, m_Groups);
    if (result != 0) return result;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestCollisionGroupsPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    const unsigned int result = RPCWireDecodeCollisionGroups(*this, stream, m_Groups);
    if (result != 0) return result;
    return stream.Finish(outLength, false);
}

CDebugCreateShipPacket::CDebugCreateShipPacket()
    : CDAPacket(FLPACKET_CLIENT_DBGCREATESHIP), Field_0x14{0.0f, 0.0f, 0.0f},
      Field_0x20{0.0f, 0.0f, 0.0f}, m_Orientation{1.0f, 0.0f, 0.0f, 0.0f},
      Field_0x3c(0), m_WideData(nullptr), m_WideCount(0), m_DataA(nullptr), m_DataSizeA(0),
      m_DataB(nullptr), m_DataSizeB(0), Field_0x50(0), Field_0x54(0), Field_0x58(0),
      Field_0x5c(0), m_ArrayCount(0), m_ArrayData(nullptr) {}

CDebugCreateShipPacket::~CDebugCreateShipPacket() {
    if (m_WideData != nullptr) ::operator delete(m_WideData);
    if (m_DataA != nullptr) ::operator delete(m_DataA);
    if (m_DataB != nullptr) ::operator delete(m_DataB);
    if (m_ArrayData != nullptr) ::operator delete(m_ArrayData);
}

unsigned int CDebugCreateShipPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b58290 / RS06c05c80.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Field_0x00, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x04, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x08, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x0c, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x10, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!RPCWirePutVector(stream, Field_0x14)) return PACKET_ENCODE_OVERFLOW;
    if (!RPCWirePutVector(stream, Field_0x20)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Reserve(16u, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    // W/X/Y/Z as integer DWORDs (06b39ec0).
    unsigned int quaternionBits[4];
    std::memcpy(&quaternionBits[0], &m_Orientation.w, 4u);
    std::memcpy(&quaternionBits[1], &m_Orientation.x, 4u);
    std::memcpy(&quaternionBits[2], &m_Orientation.y, 4u);
    std::memcpy(&quaternionBits[3], &m_Orientation.z, 4u);
    stream.PutReserved(quaternionBits, 16u);
    if (!stream.Put(&Field_0x3c, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_WideCount, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (m_WideCount != 0) {
        const unsigned int width = m_WideCount * 2u;
        if (!stream.Reserve(width, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
        // The unsigned multiply may wrap to zero, as in retail; nothing is copied then.
        stream.PutReserved(m_WideData, width);
    }
    if (!stream.Put(&m_DataSizeA, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (m_DataSizeA != 0) {
        if (!stream.PutBlock(m_DataA, m_DataSizeA)) return PACKET_ENCODE_OVERFLOW;
    }
    if (!stream.Put(&m_DataSizeB, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (m_DataSizeB != 0) {
        if (!stream.PutBlock(m_DataB, m_DataSizeB)) return PACKET_ENCODE_OVERFLOW;
    }
    if (!stream.Put(&Field_0x50, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x54, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x58, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x5c, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ArrayCount, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (m_ArrayCount != 0) {
        const unsigned int width = m_ArrayCount * 4u;
        if (!stream.Reserve(width, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
        stream.PutReserved(m_ArrayData, width);
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugCreateShipPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, Field_0x00)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x04)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x08)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x0c)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x10)) return m_MarshalError;
    if (!RPCWireGetVector(*this, stream, Field_0x14)) return m_MarshalError;
    if (!RPCWireGetVector(*this, stream, Field_0x20)) return m_MarshalError;
    if (!stream.Reserve(16u, PACKET_DECODE_OVERRUN)) return m_MarshalError;
    std::memcpy(&m_Orientation.w, MarshalBuffer(), 4u);
    std::memcpy(&m_Orientation.x, MarshalBuffer() + 4u, 4u);
    std::memcpy(&m_Orientation.y, MarshalBuffer() + 8u, 4u);
    std::memcpy(&m_Orientation.z, MarshalBuffer() + 12u, 4u);
    stream.CommitReadPointer(16u);
    if (!RPCWireGetThenStore(stream, Field_0x3c)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_WideCount)) return m_MarshalError;
    if (m_WideCount != 0) {
        // Retail doubles the count with no bound (RC 06b58a6e); a count of 0x80000000 or more
        // wraps the byte count, which then passes the room test with a short block. The port
        // fails such a count.
        if (m_WideCount > 0x7fffffffu) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        const unsigned int width = m_WideCount * 2u;
        // RC has a noncommitting preflight before allocation; RS allocates first in retail. The
        // port tests the room before allocating in both builds.
        if (!RPCWireFits(*this, width)) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        m_WideData = static_cast<wchar_t*>(::operator new(width, std::nothrow));
        if (!stream.Reserve(width, PACKET_DECODE_OVERRUN)) return m_MarshalError;
        if (width != 0) std::memcpy(m_WideData, MarshalBuffer(), width);
        stream.CommitReadPointer(width);
    }
    if (!RPCWireGetThenStore(stream, m_DataSizeA)) return m_MarshalError;
    if (m_DataSizeA != 0) {
        if (!RPCWireFits(*this, m_DataSizeA)) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        m_DataA = static_cast<unsigned char*>(::operator new(m_DataSizeA, std::nothrow));
        if (!stream.Reserve(m_DataSizeA, PACKET_DECODE_OVERRUN)) return m_MarshalError;
        std::memcpy(m_DataA, MarshalBuffer(), m_DataSizeA);
        stream.CommitReadPointer(m_DataSizeA);
    }
    if (!RPCWireGetThenStore(stream, m_DataSizeB)) return m_MarshalError;
    if (m_DataSizeB != 0) {
        if (!RPCWireFits(*this, m_DataSizeB)) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        m_DataB = static_cast<unsigned char*>(::operator new(m_DataSizeB, std::nothrow));
        if (!stream.Reserve(m_DataSizeB, PACKET_DECODE_OVERRUN)) return m_MarshalError;
        std::memcpy(m_DataB, MarshalBuffer(), m_DataSizeB);
        stream.CommitReadPointer(m_DataSizeB);
    }
    // Native alternates store-before-pointer and pointer-before-store here.
    if (!stream.Get(&Field_0x50, 4u)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x54)) return m_MarshalError;
    if (!stream.Get(&Field_0x58, 4u)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x5c)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_ArrayCount)) return m_MarshalError;
    if (m_ArrayCount != 0) {
        // Retail multiplies the count by 4 with no bound (RC 06b58d21); a count of 0x40000000
        // or more wraps the byte count the same way. The port fails such a count.
        if (m_ArrayCount > 0x3fffffffu) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        const unsigned int width = m_ArrayCount * 4u;
        if (!RPCWireFits(*this, width)) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        m_ArrayData = static_cast<unsigned int*>(::operator new(width, std::nothrow));
        if (!stream.Reserve(width, PACKET_DECODE_OVERRUN)) return m_MarshalError;
        if (width != 0) std::memcpy(m_ArrayData, MarshalBuffer(), width);
        stream.CommitReadPointer(width);
    }
    return stream.Finish(outLength, false);
}

CDebugLoadSystemPacket::CDebugLoadSystemPacket()
    : CDAPacket(FLPACKET_CLIENT_DBGLOADSYSTEM), m_Data(nullptr), m_DataSize(0) {}

CDebugLoadSystemPacket::~CDebugLoadSystemPacket() {
    if (m_Data != nullptr) ::operator delete(m_Data);
}

unsigned int CDebugLoadSystemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b58e80 / RS06c06800.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_DataSize, 4u)) return PACKET_ENCODE_OVERFLOW;
    // Retail rereads the size after the prefix store and reserves the body unconditionally
    // (a zero size copies nothing).
    if (!stream.Reserve(m_DataSize, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    stream.PutReserved(m_Data, m_DataSize);
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugLoadSystemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, m_DataSize)) return m_MarshalError;
    if (m_DataSize != 0) {
        // RC checks the body without committing its cursor; RS allocates first in retail.
        // Neither decoder has an OOM-return guard. The port tests the room before allocating in
        // both builds.
        if (!RPCWireFits(*this, m_DataSize)) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        m_Data = static_cast<char*>(::operator new(m_DataSize, std::nothrow));
        if (!stream.Reserve(m_DataSize, PACKET_DECODE_OVERRUN)) return m_MarshalError;
        std::memcpy(m_Data, MarshalBuffer(), m_DataSize);
        stream.CommitReadPointer(m_DataSize);
    }
    return stream.Finish(outLength, false);
}

unsigned int CDebugDestroyObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b59530 / RS06c06e90.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Field_0x00, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x04, 2u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugDestroyObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, Field_0x00)) return m_MarshalError;
    if (!stream.Get(&Field_0x04, 2u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CDebugConsolePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b59a00 / RS06c07360: the command is a fixed 0x80-byte block.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Field_0x00, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_Command, sizeof(m_Command))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugConsolePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Field_0x00, 4u)) return m_MarshalError;
    if (!stream.Get(m_Command, sizeof(m_Command))) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CDebugRelocateShipPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b59760 / RS06c070c0.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Field_0x00, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!RPCWirePutVector(stream, m_Position)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugRelocateShipPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Field_0x00, 4u)) return m_MarshalError;
    if (!RPCWireGetVector(*this, stream, m_Position)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CDebugFreeSystemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b591b0 / RS06c06b10.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugFreeSystemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    return stream.Finish(outLength, false);
}

CMunitionCollisionPacket::CMunitionCollisionPacket()
    : CDAPacket(FLPACKET_CLIENT_MUNCOLLISION), m_ProjectileArchID(0), m_AttackerID(0), m_ObjectID(0),
      m_SubObjID(SUBOBJ_ID_NONE), m_HitPosition{0.0f, 0.0f, 0.0f} {}

CObjectCollisionPacket::CObjectCollisionPacket()
    : CDAPacket(FLPACKET_CLIENT_OBJCOLLISION), m_TargetObjectID(0), m_TargetSubObjID(0), m_ObjectID(0),
      m_SubObjID(0), m_Damage(0.0f) {}

CBadlandsObjectCollisionPacket::CBadlandsObjectCollisionPacket()
    : CDAPacket(FLPACKET_CLIENT_BADLANDSOBJCOLLISION), m_BadLandsObjID(0), m_SubObjID(0), m_ObjectID(0) {}

CMineAsteroidPacket::CMineAsteroidPacket()
    : CDAPacket(FLPACKET_CLIENT_MINEASTEROID), m_Position{0.0f, 0.0f, 0.0f} {}

CSetManeuverPacket::CSetManeuverPacket()
    : CDAPacket(FLPACKET_CLIENT_SETMANEUVER), m_ShipFrom(0), m_ObjectID(0), m_Flag(0) {}

CRequestEventPacket::CRequestEventPacket() : CDAPacket(FLPACKET_CLIENT_REQUEST_EVENT) {}
CRequestCancelPacket::CRequestCancelPacket() : CDAPacket(FLPACKET_CLIENT_REQUEST_CANCEL) {}

unsigned int CMunitionCollisionPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b532f0 / RS06c01820.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ProjectileArchID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_AttackerID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SubObjID, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!RPCWirePutVector(stream, m_HitPosition)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CMunitionCollisionPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, m_ProjectileArchID)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_AttackerID)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_ObjectID)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_SubObjID)) return m_MarshalError;
    if (!RPCWireGetVector(*this, stream, m_HitPosition)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CObjectCollisionPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b53910 / RS06c01e40.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SubObjID, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TargetObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TargetSubObjID, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_Damage)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CObjectCollisionPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, m_ObjectID)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_SubObjID)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_TargetObjectID)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_TargetSubObjID)) return m_MarshalError;
    if (!stream.Get(&m_Damage, 4u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CMineAsteroidPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b53c60 / RS06c02190.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_SystemID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!RPCWirePutVector(stream, m_Position)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_LootID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SecondaryLoot, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Quantity, 4u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CMineAsteroidPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_SystemID, 4u)) return m_MarshalError;
    if (!RPCWireGetVector(*this, stream, m_Position)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_LootID)) return m_MarshalError;
    if (!stream.Get(&m_SecondaryLoot, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Quantity, 4u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CSetManeuverPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    const unsigned int* fields[3] = { &m_ShipFrom, &m_ObjectID, &m_Flag };
    return RPCWireEncodeDwords(*this, fields, 3u, bufferHolder, capacity, outLength);
}

unsigned int CSetManeuverPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    unsigned int* fields[3] = { &m_ShipFrom, &m_ObjectID, &m_Flag };
    return RPCWireDecodeDwords(*this, fields, 3u, buffer, size, outLength);
}

unsigned int CRequestEventPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b59f60 / RS06bf2440.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_EventType, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ShipID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TargetID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SecondID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Flag, 1u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestEventPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, m_EventType)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_ShipID)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_TargetID)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_SecondID)) return m_MarshalError;
    if (!stream.Get(&m_Flag, 1u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CRequestCancelPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b5a280 / RS06bf2760.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_EventType, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ShipID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TargetID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x0c, 1u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestCancelPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, m_EventType)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_ShipID)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_TargetID)) return m_MarshalError;
    if (!stream.Get(&Field_0x0c, 1u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CBadlandsObjectCollisionPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b53690 / RS06c01bc0.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SubObjID, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_BadLandsObjID, 4u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CBadlandsObjectCollisionPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, m_ObjectID)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_SubObjID)) return m_MarshalError;
    if (!stream.Get(&m_BadLandsObjID, 4u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int RPCWireEncodeDwords(CDAPacket& packet, const unsigned int* const* fields,
    unsigned int fieldCount, unsigned char** bufferHolder, unsigned int capacity,
    unsigned int* outLength) {
    // Shared by the DWORD-record encoders (e.g. CLIENT 0x2b RC06b3ada0, 0x37 RC06b559c0,
    // 0x2f RC06b59cb0).
    CRPCWireStream stream(packet, bufferHolder, capacity);
    stream.PutHeader();
    for (unsigned int index = 0; index < fieldCount; ++index) {
        if (!stream.Put(fields[index], 4u)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int RPCWireDecodeDwords(CDAPacket& packet, unsigned int* const* fields,
    unsigned int fieldCount, const unsigned char* buffer, unsigned int size,
    unsigned int* outLength) {
    CRPCWireStream stream(packet, const_cast<unsigned char*>(buffer), size);
    for (unsigned int index = 0; index < fieldCount; ++index) {
        if (index + 1u < fieldCount) {
            // Native commits the moving pointer before storing every non-final
            // payload field; the final field is stored before pointer commit.
            unsigned int value;
            if (!stream.Get(&value, 4u)) return packet.m_MarshalError;
            *fields[index] = value;
        } else {
            if (!stream.Get(fields[index], 4u)) return packet.m_MarshalError;
        }
    }
    return stream.Finish(outLength, false);
}

unsigned int CRequestInvincibilityPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ShipID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Reason, 1u)) return m_MarshalError;
    if (!stream.Get(&m_Invincible, 1u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CRequestInvincibilityPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b5b150 / RS06c081e0.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ShipID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Reason, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Invincible, 1u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestUseItemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_ItemID, 2u)) return m_MarshalError;
    if (!stream.Get(&m_Count, 2u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CRequestUseItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b5ae70 / RS06c07f00.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ItemID, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Count, 2u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestRemoveItemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_EquipID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Count, 4u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CRequestRemoveItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b52590 / RS06c01400: failure returns 0x16 without rewriting the sticky m_MarshalError.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_EquipID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Count, 4u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

CRequestInvincibilityPacket::CRequestInvincibilityPacket()
    : CDAPacket(FLPACKET_CLIENT_REQINVINCIBILITY), m_ShipID(0), m_Reason(0), m_Invincible(0) {}

CRequestUseItemPacket::CRequestUseItemPacket()
    : CDAPacket(FLPACKET_CLIENT_REQUEST_USE_ITEM), m_ObjectID(0), m_ItemID(0), m_Count(0) {}

CRequestRemoveItemPacket::CRequestRemoveItemPacket()
    : CDAPacket(FLPACKET_CLIENT_REQREMOVEITEM), m_EquipID(0), m_Count(-1) {}

CItemChangePacketBase::CItemChangePacketBase(unsigned int packetTypeID)
    : CDAPacket(packetTypeID), m_Count(0), m_Health(0.0f), m_Mounted(0),
      m_HardpointSize(0), m_Hardpoint(nullptr) {}

CItemChangePacketBase::~CItemChangePacketBase() {
    if (m_Hardpoint != nullptr) ::operator delete(m_Hardpoint);
}

void CItemChangePacketBase::CopyHardpoint(const void* data, unsigned int size) {
    if (size == 0 || data == nullptr)
        return;
    // Replacing an existing pointer without freeing it is native behavior.
    m_Hardpoint = static_cast<char*>(::operator new(size, std::nothrow));
    std::memcpy(m_Hardpoint, data, size);
    m_HardpointSize = size;
}

unsigned int CItemChangePacketBase::EncodeFields(const unsigned int& selector,
    unsigned char** bufferHolder, unsigned int capacity, unsigned int* outLength) {
    // RC06b52820 / RS06be2d50 (ADDITEM) and RC06b52cc0 / RS06be31e0 (MODIFYITEM).
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&selector, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Count, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_Health)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Mounted, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_HardpointSize, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (m_HardpointSize != 0 && !stream.PutBlock(m_Hardpoint, m_HardpointSize)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CItemChangePacketBase::DecodeFields(unsigned int& selector,
    const unsigned char* buffer, unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&selector, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Count, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Health, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Mounted, 1u)) return m_MarshalError;
    if (!stream.Get(&m_HardpointSize, 4u)) return m_MarshalError;
    if (m_HardpointSize != 0) {
        // Retail takes any 32-bit size; Server.dll interns the name (StringAlloc). The port fails
        // a hardpoint block above RPC_HARDPOINT_MAX_SIZE.
        if (m_HardpointSize > RPC_HARDPOINT_MAX_SIZE) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        // RC's preflight does not commit the body cursor. RS allocates before the bounds
        // check and has no allocation-failure return, in retail. The port follows RC.
        if (!RPCWireFits(*this, m_HardpointSize)) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        m_Hardpoint = static_cast<char*>(::operator new(m_HardpointSize, std::nothrow));
        if (m_Hardpoint == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(m_Hardpoint, m_HardpointSize)) return m_MarshalError;
        // Retail hands the block on as a C string without a terminator test (Server.dll's
        // ReqAddItem / ReqModifyItem StringAlloc it); the port refuses one whose last byte is
        // not 0.
        if (m_Hardpoint[m_HardpointSize - 1] != '\0') {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
    }
    return stream.Finish(outLength, false);
}

CClientInfoRequestPacketBase::CClientInfoRequestPacketBase(unsigned int packetTypeID)
    : CDAPacket(packetTypeID) {}

unsigned int CClientInfoRequestPacketBase::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b54f70 / RS06c03190 (BASEINFO) and RC06b551d0 / RS06c033f0 (LOCATIONINFO).
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Full, 1u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CClientInfoRequestPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Full, 1u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

void CRequestLaunchPacket::Dump(std::ostream& out) const {
    out << "   Object ID: " << m_Value << "\n";
}

CCreateNewCharacterPacket::CCreateNewCharacterPacket()
    : CDAPacket(FLPACKET_CLIENT_CREATENEWCHAR) {
    // Retail (RC 06b48a40) leaves the name as the heap block held it, and a name of length 0
    // on the wire never writes it before the dispatcher copies it with wcscpy; the port
    // starts it empty.
    m_Name[0] = L'\0';
}

CCharacterIDPacketBase::CCharacterIDPacketBase(unsigned int id)
    : CDAPacket(id) {
    // Native sets only Buffer[0]; the port's CHARACTER_ID also initializes the unused tail,
    // which the strlen-based wire body never reaches.
    m_CharacterID.Buffer[0] = '\0';
}

unsigned int CCharacterIDPacketBase::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b56560 / RS06c03f80 (SELECTCHARACTER) and RC06b562a0 / RS06c03cd0.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned short length = static_cast<unsigned short>(
        std::strlen(m_CharacterID.Buffer));
    if (!stream.Put(&length, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_CharacterID.Buffer, length)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CCharacterIDPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned short length;
    if (!stream.Get(&length, 2u)) return m_MarshalError;
    // The RC body's explicit error (the RS copy has no bound); the prefix pointer is committed
    // already, m_MarshalError remains zero and the body length is not reserved.
    if (length >= 0x200u) return 0x4au;
    if (!stream.Get(m_CharacterID.Buffer, length)) return m_MarshalError;
    m_CharacterID.Buffer[length] = '\0';
    return stream.Finish(outLength, false);
}

// These string helpers return an error without writing m_MarshalError. Their
// strict capacity comparison and delayed pointer commit differ from scalar IO.
static unsigned int RPCEncodeWideString(CDAPacket& packet, const wchar_t* value) {
    unsigned char* destination = packet.MarshalBuffer();
    packet.m_MarshalCursor += 2u;
    if (packet.m_MarshalCursor >= packet.m_MarshalLimit) return PACKET_ENCODE_OVERFLOW;
    const unsigned short length = static_cast<unsigned short>(std::wcslen(value));
    std::memcpy(destination, &length, 2u);
    const unsigned int byteCount = static_cast<unsigned int>(length) * 2u;
    packet.m_MarshalCursor += byteCount;
    destination += 2u;
    if (packet.m_MarshalCursor >= packet.m_MarshalLimit) return PACKET_ENCODE_OVERFLOW;
    std::memcpy(destination, value, byteCount);
    packet.SetMarshalBuffer(destination + byteCount);
    return 0;
}

static unsigned int RPCDecodeWideString(CDAPacket& packet, wchar_t** value) {
    unsigned char* source = packet.MarshalBuffer();
    packet.m_MarshalCursor += 2u;
    if (packet.m_MarshalCursor >= packet.m_MarshalLimit) return PACKET_DECODE_OVERRUN;
    unsigned short length;
    std::memcpy(&length, source, 2u);
    source += 2u;
    const unsigned int byteCount = static_cast<unsigned int>(length) * 2u;
    packet.m_MarshalCursor += byteCount;
    if (packet.m_MarshalCursor >= packet.m_MarshalLimit) return PACKET_DECODE_OVERRUN;
    *value = nullptr;
    if (length != 0) {
        *value = static_cast<wchar_t*>(::operator new(byteCount + 2u, std::nothrow));
        // Native has no OOM branch. A zero-length value leaves the input pointer untouched.
        std::memcpy(*value, source, byteCount);
        (*value)[length] = L'\0';
        packet.SetMarshalBuffer(source + byteCount);
    }
    return 0;
}

unsigned int CCreateNewCharacterPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b55eb0 / RS06c038b0.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (RPCEncodeWideString(*this, m_Name) != 0) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_FactionID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_BaseID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_PackageID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_PilotID, 4u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CCreateNewCharacterPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    wchar_t* decodedName;
    if (RPCDecodeWideString(*this, &decodedName) != 0) return PACKET_DECODE_OVERRUN;
    if (decodedName != nullptr) {
        // RC 06b560ac: at most 24 characters, the last one 0 (SCreateCharacterInfo::Name). The RS
        // copy uses an unbounded wcscpy.
        std::wcsncpy(m_Name, decodedName, 24u);
        m_Name[23] = L'\0';
        ::operator delete(decodedName);
    }
    if (!stream.Get(&m_FactionID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_BaseID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_PackageID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_PilotID, 4u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

void CCharacterIDPacketBase::Dump(std::ostream& out) const {
    out << "   Character: " << m_CharacterID.Buffer << "\n";
}

void CCreateNewCharacterPacket::Dump(std::ostream& out) const {
    // Retail (both DLLs) inserts the name's address via operator<<(const void*), not its text.
    out << "   Name: " << static_cast<const void*>(m_Name)
        << "   Fac: " << m_FactionID << "   Base: " << m_BaseID
        << "   Pkg: " << m_PackageID << "   Pilot: " << m_PilotID << "\n";
}

CUpdateObjectPacket::CUpdateObjectPacket() : CDAPacket(FLPACKET_COMMON_UPDATEOBJECT) {
    m_Position.x = 0.0f;
    m_Position.y = 0.0f;
    m_Position.z = 0.0f;
    m_Orientation.w = 1.0f;
    m_Orientation.x = 0.0f;
    m_Orientation.y = 0.0f;
    m_Orientation.z = 0.0f;
}

CPlayerTradePacket::CPlayerTradePacket()
    : CDAPacket(FLPACKET_COMMON_PLAYER_TRADE), m_Action(0), m_Reason(0), m_TargetPlayer(0), m_Money(0),
      m_Accepted(0), m_EquipArchID(0xffffffffu), m_EquipCount(0), m_EquipHealth(0.0f) {}

unsigned int CPlayerTradePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b68c90 / RS06bfff80.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned char actionByte = static_cast<unsigned char>(m_Action);
    if (!stream.Put(&actionByte, 1u)) return PACKET_ENCODE_OVERFLOW;
    const bool isMPServer = IsMPServer();
    bool countTarget = isMPServer;
    bool needTarget = true;
    // The selector is the full DWORD, even though only its low byte was emitted.
    switch (m_Action) {
    case PLAYER_TRADE_INITIATE_TRADE:
    case PLAYER_TRADE_REQUEST_TRADE:
    case PLAYER_TRADE_STOP_TRADE_REQUEST:
        countTarget = true;
        break;
    case PLAYER_TRADE_TERMINATE_TRADE: {
        const unsigned char reasonByte = static_cast<unsigned char>(m_Reason);
        if (!stream.Put(&reasonByte, 1u)) return PACKET_ENCODE_OVERFLOW;
        needTarget = false;
        break;
    }
    case PLAYER_TRADE_SET_TRADE_MONEY:
        if (!stream.Put(&m_Money, 4u)) return PACKET_ENCODE_OVERFLOW;
        break;
    case PLAYER_TRADE_ADD_TRADE_EQUIP:
        if (!stream.Put(&m_EquipArchID, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_EquipCount, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutFloat(m_EquipHealth)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_EquipID, 2u)) return PACKET_ENCODE_OVERFLOW;
        break;
    case PLAYER_TRADE_DEL_TRADE_EQUIP:
        if (!stream.Put(&m_EquipArchID, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_EquipCount, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_EquipID, 2u)) return PACKET_ENCODE_OVERFLOW;
        break;
    case PLAYER_TRADE_ACCEPT_TRADE:
        if (!stream.Put(&m_Accepted, 1u)) return PACKET_ENCODE_OVERFLOW;
        break;
    default:
        needTarget = false;
        break;
    }
    if (needTarget) {
        // The target DWORD is counted only in this direction, but the sticky m_MarshalError is
        // tested on every path before it is written.
        if (countTarget) stream.Reserve(4u, PACKET_ENCODE_OVERFLOW);
        if (m_MarshalError != 0) return PACKET_ENCODE_OVERFLOW;
        stream.PutReserved(&m_TargetPlayer, 4u);
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CPlayerTradePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned char actionByte;
    if (!stream.Get(&actionByte, 1u)) return m_MarshalError;
    m_Action = actionByte;
    const bool countDirectedTarget = !IsMPServer();
    bool countTarget = countDirectedTarget;
    bool needTarget = true;
    switch (m_Action) {
    case PLAYER_TRADE_INITIATE_TRADE:
    case PLAYER_TRADE_REQUEST_TRADE:
    case PLAYER_TRADE_STOP_TRADE_REQUEST:
        countTarget = true;
        break;
    case PLAYER_TRADE_TERMINATE_TRADE: {
        signed char reasonByte;
        if (!stream.Get(&reasonByte, 1u)) return m_MarshalError;
        m_Reason = reasonByte;
        needTarget = false;
        break;
    }
    case PLAYER_TRADE_SET_TRADE_MONEY:
        if (!stream.Get(&m_Money, 4u)) return m_MarshalError;
        break;
    case PLAYER_TRADE_ADD_TRADE_EQUIP:
        if (!stream.Get(&m_EquipArchID, 4u)) return m_MarshalError;
        if (!stream.Get(&m_EquipCount, 4u)) return m_MarshalError;
        if (!stream.Get(&m_EquipHealth, 4u)) return m_MarshalError; // Native integer bit-copy.
        if (!stream.Get(&m_EquipID, 2u)) return m_MarshalError;
        break;
    case PLAYER_TRADE_DEL_TRADE_EQUIP:
        if (!stream.Get(&m_EquipArchID, 4u)) return m_MarshalError;
        if (!stream.Get(&m_EquipCount, 4u)) return m_MarshalError;
        if (!stream.Get(&m_EquipID, 2u)) return m_MarshalError;
        break;
    case PLAYER_TRADE_ACCEPT_TRADE: {
        unsigned char accepted;
        if (!stream.Get(&accepted, 1u)) return m_MarshalError;
        m_Accepted = static_cast<unsigned char>(accepted != 0);
        if (countDirectedTarget && !stream.Reserve(4u, PACKET_ENCODE_OVERFLOW)) return m_MarshalError;
        // Native decoder bug kept: writes the packet's m_TargetPlayer INTO the input instead of
        // reading it (RS06c004ab / RC06b691bb). The target stays unchanged; the input advances.
        // On the server (IsMPServer) nothing reserves the dword and retail writes it past the
        // counted end of the message; the port only advances there.
        if (countDirectedTarget)
            stream.PutUncounted(&m_TargetPlayer, 4u);
        else
            stream.CommitReadPointer(4u);
        needTarget = false;
        break;
    }
    default:
        needTarget = false;
        break;
    }
    if (needTarget) {
        if (countTarget && !stream.Reserve(4u, PACKET_DECODE_OVERRUN)) return m_MarshalError;
        // Uncounted (sub-types 0x04, 0x08, 0x10 on the server) retail reads the dword after the
        // counted end whether or not the message holds it (RC06b6921b); the port reads it only
        // when it lies inside the received bytes, else the target keeps its value.
        if (countTarget || m_MarshalCursor + 4u <= m_MarshalLimit)
            stream.GetUncounted(&m_TargetPlayer, 4u);
        else
            stream.CommitReadPointer(4u);
    }
    return stream.Finish(outLength, false);
}

CChatMsgPacket::CChatMsgPacket()
    : CDAPacket(FLPACKET_COMMON_CHATMSG), m_TargetID(0), m_SenderID(0), m_DataSize(0), m_Data(nullptr) {}

CChatMsgPacket::~CChatMsgPacket() {
    if (m_Data != nullptr) ::operator delete(m_Data);
}

unsigned int CChatMsgPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b678c0 / RS06bfebd0.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_DataSize, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_Data, m_DataSize)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TargetID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SenderID, 4u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CChatMsgPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_DataSize, 4u)) return m_MarshalError;
    // RC preflights without committing the cursor; RS allocates first in retail. The port tests
    // the room before allocating in both builds.
    if (!RPCWireFits(*this, m_DataSize)) {
        m_MarshalError = PACKET_DECODE_OVERRUN;
        return m_MarshalError;
    }
    // Both native decoders replace the pointer unconditionally (leaking any previous one).
    m_Data = static_cast<unsigned char*>(::operator new(m_DataSize, std::nothrow));
    // RC's null test (the RS copy has none); m_MarshalError and the decoded size remain intact.
    if (m_Data == nullptr) return PACKET_NO_MEMORY;
    if (!stream.Get(m_Data, m_DataSize)) return m_MarshalError;
    if (!stream.Get(&m_TargetID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_SenderID, 4u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

CPopUpDialogPacket::CPopUpDialogPacket()
    : CDAPacket(FLPACKET_COMMON_POP_UP_DIALOG), m_TitleSize(0), m_TitleData(nullptr), m_TextSize(0), m_TextData(nullptr), m_Buttons(0) {}

CPopUpDialogPacket::~CPopUpDialogPacket() {
    if (m_TextData != nullptr) ::operator delete(m_TextData);
    if (m_TitleData != nullptr) ::operator delete(m_TitleData);
}

unsigned int CPopUpDialogPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b66a10 / RS06bfdde0.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_TitleSize, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_TitleData, m_TitleSize)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TextSize, 4u)) return PACKET_ENCODE_OVERFLOW;
    // Native announces m_TextSize but reserves and copies m_TitleSize from the second block.
    if (!stream.PutBlock(m_TextData, m_TitleSize)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Buttons, 4u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

CCommonBufferPacketBase::CCommonBufferPacketBase(unsigned int id,
    bool inNullTerminate)
    : CDAPacket(id), m_Data(nullptr), m_OwnsData(false), m_NullTerminate(inNullTerminate) {}

CCommonBufferPacketBase::~CCommonBufferPacketBase() {
    if (m_OwnsData && m_Data != nullptr) {
        ::operator delete(m_Data);
        m_Data = nullptr;
    }
}

void CCommonBufferPacketBase::BorrowData(unsigned char* inData, unsigned int size) {
    m_Data = inData;
    m_DataSize = size;
}

void CCommonBufferPacketBase::AdoptData(unsigned char* inData, unsigned int size) {
    m_Data = inData;
    m_DataSize = size;
    m_OwnsData = true;
}

void CCommonBufferPacketBase::CopyData(const void* inData, unsigned int size) {
    m_Data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
    std::memcpy(m_Data, inData, size);
    m_DataSize = size;
    m_OwnsData = true;
}

void CCommonBufferPacketBase::CopyDataIfNull(const void* inData, unsigned int size) {
    if (m_Data == nullptr) {
        m_Data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
        m_OwnsData = true;
    }
    std::memcpy(m_Data, inData, size);
    m_DataSize = size;
}

unsigned int CCommonBufferPacketBase::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // Eight COMMON bodies, e.g. COMMON 0x11 RC06b65e50 / RS06bfd2d0: the size is reread after
    // the prefix store and reserved unconditionally; failure returns 0x16 without rewriting the
    // sticky m_MarshalError.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_DataSize, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_Data, m_DataSize)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CCommonBufferPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_DataSize, 4u)) return m_MarshalError;
    // RC (06b66006) preflights without committing the cursor, as cursor + size in 32 bits, so a
    // size near 2^32 wraps and passes; RS (06bfd480) allocates before its only body check. The
    // port tests the room before allocating in both builds.
    if (!RPCWireFits(*this, m_DataSize)) {
        m_MarshalError = PACKET_DECODE_OVERRUN;
        return m_MarshalError;
    }
    if (m_Data == nullptr) {
        // Only SET_WEAPON_GROUP reserves a terminator. The allocation follows the
        // payload bounds check above; an existing pointer is never resized.
        const unsigned int allocationSize = m_DataSize + (m_NullTerminate ? 1u : 0u);
        m_Data = static_cast<unsigned char*>(::operator new(allocationSize, std::nothrow));
        // RC returns allocation error 5 with m_MarshalError still zero and without
        // changing ownership; RS has no allocation-failure branch here.
        if (m_Data == nullptr) return PACKET_NO_MEMORY;
        m_OwnsData = true;
    }
    if (!stream.Get(m_Data, m_DataSize)) return m_MarshalError;
    if (m_NullTerminate) m_Data[m_DataSize] = 0;
    return stream.Finish(outLength, false);
}

unsigned int RPCWireDecodeOwnedBlock(CDAPacket& packet, CRPCWireStream& stream,
    unsigned int& blockSize, unsigned char*& data) {
    if (!stream.Get(&blockSize, 4u)) return packet.m_MarshalError;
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

namespace {
const double FIRE_SMALL_LIMIT = 64.0;             // PE 06c0e338
const double FIRE_MEDIUM_LIMIT = 8192.0;          // PE 06c0e330
const float FIRE_SMALL_PRE_SCALE = 0.015625f;       // PE 06c0e32c: 0000803c
const float FIRE_MEDIUM_PRE_SCALE = 0.0001220703125f; // PE 06c0e328: 00000039
const double FIRE_SMALL_SCALE = 127.0;            // PE 06c0df40
const double FIRE_MEDIUM_SCALE = 32767.0;          // PE 06c0e320
const double FIRE_SMALL_INVERSE = 64.0 / 127.0;    // PE 06c0e348: 080402814020e03f
const double FIRE_MEDIUM_INVERSE = 8192.0 / 32767.0; // PE 06c0e340: 800040002000d03f
const double UPDATE_INVERSE_SCALE = 1.0 / 127.0;   // PE 06c0df48: 080402814020803f

// UPDATEOBJECT performs FLD/FMUL before committing the position or W pointer, and only then calls
// _ftol; the ordering matters around an unmasked FP exception. The commit stores the destination
// cached before the preceding payload write plus its width; it never rereads m_MarshalPtr.
unsigned char RPCUpdateQuantize(const float& value, unsigned int* pointerToCommit,
    unsigned int committedPointer) {
    const float* source = &value;
    unsigned short oldControl;
    unsigned short truncateControl;
    __int64 quantized;
    __asm {
        mov ecx, source
        fld dword ptr [ecx]
        fmul qword ptr FIRE_SMALL_SCALE
        mov ecx, pointerToCommit
        test ecx, ecx
        jz UpdateConversion
        mov eax, committedPointer
        mov dword ptr [ecx], eax
    UpdateConversion:
        fnstcw oldControl
        mov ax, oldControl
        or ax, 0c00h
        mov truncateControl, ax
        fldcw truncateControl
        fistp qword ptr quantized
        fldcw oldControl
    }
    return static_cast<unsigned char>(quantized);
}

void RPCUpdateExpand(signed char encoded, float& value) {
    const int quantized = encoded;
    float* destination = &value;
    __asm {
        mov ecx, destination
        fild dword ptr quantized
        fmul qword ptr UPDATE_INVERSE_SCALE
        fstp dword ptr [ecx]
    }
}

// Retail's x87 test sends equal, greater and unordered (NaN) on to the next tier; only
// strictly-less selects a tier. Z has only the small comparison in retail.
unsigned char RPCFirePickTier(const float& value, bool hasMediumTier) {
    const float* source = &value;
    unsigned char tier;
    if (hasMediumTier) {
        __asm {
            mov ecx, source
            xor edx, edx
            fld dword ptr [ecx]
            fabs
            fcom qword ptr FIRE_SMALL_LIMIT
            fnstsw ax
            test ah, 5
            jp FireTryMedium
            fstp st(0)
            mov dl, 1
            jmp FireTierDone
        FireTryMedium:
            fcomp qword ptr FIRE_MEDIUM_LIMIT
            fnstsw ax
            test ah, 5
            jp FireTierDone
            mov dl, 2
        FireTierDone:
            mov tier, dl
        }
    } else {
        __asm {
            mov ecx, source
            xor edx, edx
            fld dword ptr [ecx]
            fabs
            fcomp qword ptr FIRE_SMALL_LIMIT
            fnstsw ax
            test ah, 5
            jp FireSmallDone
            mov dl, 1
        FireSmallDone:
            mov tier, dl
        }
    }
    return tier;
}

// Native FMUL float followed by FMUL double, then _ftol's truncating signed
// integer conversion. Tier selection bounds the finite result to +/-32767.
unsigned int RPCFireQuantize(const float& value, bool medium) {
    const float* source = &value;
    const float* preScale = medium ? &FIRE_MEDIUM_PRE_SCALE : &FIRE_SMALL_PRE_SCALE;
    const double* scale = medium ? &FIRE_MEDIUM_SCALE : &FIRE_SMALL_SCALE;
    unsigned short oldControl;
    unsigned short truncateControl;
    __int64 quantized;
    __asm {
        mov ecx, source
        mov eax, preScale
        mov edx, scale
        fld dword ptr [ecx]
        fmul dword ptr [eax]
        fmul qword ptr [edx]
        fnstcw oldControl
        mov ax, oldControl
        or ax, 0c00h
        mov truncateControl, ax
        fldcw truncateControl
        fistp qword ptr quantized
        fldcw oldControl
    }
    return static_cast<unsigned int>(quantized);
}

bool RPCFirePutComponent(CRPCWireStream& stream, const float& value,
    unsigned char flags, unsigned char smallBit, unsigned char mediumBit) {
    if ((flags & smallBit) != 0) {
        const unsigned char quantized = static_cast<unsigned char>(RPCFireQuantize(value, false));
        return stream.Put(&quantized, 1u);
    }
    if ((flags & mediumBit) != 0) {
        const unsigned short quantized = static_cast<unsigned short>(RPCFireQuantize(value, true));
        return stream.Put(&quantized, 2u);
    }
    return stream.PutFloat(value);
}

bool RPCFireGetComponent(CRPCWireStream& stream, float& value,
    unsigned char flags, unsigned char smallBit, unsigned char mediumBit,
    bool smallCommitBefore, bool mediumCommitBefore) {
    int quantized;
    unsigned int width;
    bool commitBefore;
    const double* scale;
    if ((flags & smallBit) != 0) {
        signed char encoded;
        if (!stream.GetBeforePointerCommit(&encoded, 1u)) return false;
        quantized = encoded;
        width = 1u;
        commitBefore = smallCommitBefore;
        scale = &FIRE_SMALL_INVERSE;
    } else if ((flags & mediumBit) != 0) {
        short encoded;
        if (!stream.GetBeforePointerCommit(&encoded, 2u)) return false;
        quantized = encoded;
        width = 2u;
        commitBefore = mediumCommitBefore;
        scale = &FIRE_MEDIUM_INVERSE;
    } else {
        // Uncompressed decoding copies integer bits, unlike float encoding.
        return stream.Get(&value, 4u);
    }
    if (commitBefore) stream.CommitReadPointer(width);
    float* destination = &value;
    __asm {
        mov eax, scale
        mov ecx, destination
        fild dword ptr quantized
        fmul qword ptr [eax]
        fstp dword ptr [ecx]
    }
    if (!commitBefore) stream.CommitReadPointer(width);
    return true;
}
} // namespace

unsigned int CUpdateObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b64c70 / RS06bfc0f0.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_State, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Reserve(12u, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    // Integer copy of the position; the pointer commit is delayed past the next FMUL.
    unsigned int positionBits[3];
    std::memcpy(&positionBits[0], &m_Position.x, 4u);
    std::memcpy(&positionBits[1], &m_Position.y, 4u);
    std::memcpy(&positionBits[2], &m_Position.z, 4u);
    const unsigned int positionDestination = m_MarshalPtr;
    std::memcpy(reinterpret_cast<void*>(positionDestination), positionBits, 12u);
    // All four conversions precede the first quaternion-byte capacity check.
    const unsigned char x = RPCUpdateQuantize(m_Orientation.x, &m_MarshalPtr,
        positionDestination + 12u);
    const unsigned char y = RPCUpdateQuantize(m_Orientation.y, nullptr, 0u);
    const unsigned char z = RPCUpdateQuantize(m_Orientation.z, nullptr, 0u);
    const unsigned char w = RPCUpdateQuantize(m_Orientation.w, nullptr, 0u);
    if (!stream.Put(&x, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&y, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&z, 1u)) return PACKET_ENCODE_OVERFLOW;
    // w is stored at the cached destination, the extra value's FLD/FMUL follows, then the
    // pointer commit, then _ftol.
    if (!stream.Reserve(1u, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    const unsigned int wDestination = m_MarshalPtr;
    std::memcpy(reinterpret_cast<void*>(wDestination), &w, 1u);
    const unsigned char throttleByte = RPCUpdateQuantize(m_Throttle, &m_MarshalPtr, wDestination + 1u);
    if (!stream.Put(&throttleByte, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_UpdateTime)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CUpdateObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_State, 1u)) return m_MarshalError;
    if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Position, 12u)) return m_MarshalError;
    signed char x;
    signed char y;
    signed char z;
    signed char w;
    // Native reads and commits all four bytes before modifying the quaternion.
    if (!stream.Get(&x, 1u)) return m_MarshalError;
    if (!stream.Get(&y, 1u)) return m_MarshalError;
    if (!stream.Get(&z, 1u)) return m_MarshalError;
    if (!stream.Get(&w, 1u)) return m_MarshalError;
    RPCUpdateExpand(x, m_Orientation.x);
    RPCUpdateExpand(y, m_Orientation.y);
    RPCUpdateExpand(z, m_Orientation.z);
    RPCUpdateExpand(w, m_Orientation.w);
    signed char throttleByte;
    if (!stream.Get(&throttleByte, 1u)) return m_MarshalError;
    RPCUpdateExpand(throttleByte, m_Throttle);
    if (!stream.Get(&m_UpdateTime, 4u)) return m_MarshalError; // Integer bit-copy, no x87.
    return stream.Finish(outLength, false);
}

unsigned int CPopUpDialogPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // Retail ignores both helper results, including RC's allocation error 5.
    // A sticky marshal error still advances each later checked field's cursor.
    RPCWireDecodeOwnedBlock(*this, stream, m_TitleSize, m_TitleData);
    RPCWireDecodeOwnedBlock(*this, stream, m_TextSize, m_TextData);
    if (!stream.Get(&m_Buttons, 4u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// CLIENT_LOGIN: the native constructor leaves both string buffers and the creation byte
// uninitialized.
CClientLoginPacket::CClientLoginPacket() : CDAPacket(FLPACKET_CLIENT_LOGIN) {}

unsigned int CClientLoginPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b56850 / RS06c04260.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_CreateFlag, 1u)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char accountLength = static_cast<unsigned char>(std::wcslen(m_AccountName));
    const unsigned char passwordLength = static_cast<unsigned char>(std::wcslen(m_Password));
    if (!stream.Put(&accountLength, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&passwordLength, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (accountLength != 0) {
        // This mutation precedes the account-buffer capacity check in retail.
        _wcslwr(m_AccountName);
        if (!stream.PutBlock(m_AccountName, static_cast<unsigned int>(accountLength) * 2u)) return PACKET_ENCODE_OVERFLOW;
    }
    if (passwordLength != 0) {
        if (!stream.PutBlock(m_Password, static_cast<unsigned int>(passwordLength) * 2u)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CClientLoginPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // Native clears exactly 0x402 bytes, including m_CreateFlag and one pad byte.
    std::memset(m_AccountName, 0, sizeof(m_AccountName));
    std::memset(m_Password, 0, sizeof(m_Password));
    m_CreateFlag = 0;
    m_Padding[0] = 0;
    if (!stream.Get(&m_CreateFlag, 1u)) return m_MarshalError;
    unsigned char accountLength;
    unsigned char passwordLength;
    if (!stream.Get(&accountLength, 1u)) return m_MarshalError;
    if (!stream.Get(&passwordLength, 1u)) return m_MarshalError;
    if (accountLength != 0) {
        if (!stream.Get(m_AccountName, static_cast<unsigned int>(accountLength) * 2u)) return m_MarshalError;
        m_AccountName[accountLength] = L'\0';
    }
    if (passwordLength != 0) {
        if (!stream.Get(m_Password, static_cast<unsigned int>(passwordLength) * 2u)) return m_MarshalError;
        m_Password[passwordLength] = L'\0';
    }
    return stream.Finish(outLength, false);
}

void CClientLoginPacket::Dump(std::ostream& out) const {
    out << "   Account: " << static_cast<const void*>(m_AccountName) << "\n";
}

CFireWeaponPacket::CFireWeaponPacket() : CDAPacket(FLPACKET_COMMON_FIREWEAPON), m_ObjectID(0) {
    m_TargetPos.x = FLT_MAX;
    m_TargetPos.y = FLT_MAX;
    m_TargetPos.z = FLT_MAX;
}

unsigned int CFireWeaponPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b651f0 / RS06bfc670.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (SinglePlayer()) {
        if (!RPCWirePutVector(stream, m_TargetPos)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char count = static_cast<unsigned char>(m_Hardpoints.size());
        if (!stream.Put(&count, 1u)) return PACKET_ENCODE_OVERFLOW;
    } else {
        unsigned char flags = RPCFirePickTier(m_TargetPos.x, true);
        flags |= static_cast<unsigned char>(RPCFirePickTier(m_TargetPos.y, true) << 2);
        flags |= static_cast<unsigned char>(RPCFirePickTier(m_TargetPos.z, false) << 4);
        if (m_Hardpoints.size() == 1u) flags |= FIRE_WEAPON_ONE_HARDPOINT;
        if (!stream.Put(&flags, 1u)) return PACKET_ENCODE_OVERFLOW;
        if (!RPCFirePutComponent(stream, m_TargetPos.x, flags, FIRE_WEAPON_X_SMALL, FIRE_WEAPON_X_MEDIUM)) return PACKET_ENCODE_OVERFLOW;
        if (!RPCFirePutComponent(stream, m_TargetPos.y, flags, FIRE_WEAPON_Y_SMALL, FIRE_WEAPON_Y_MEDIUM)) return PACKET_ENCODE_OVERFLOW;
        if (!RPCFirePutComponent(stream, m_TargetPos.z, flags, FIRE_WEAPON_Z_SMALL, FIRE_WEAPON_Z_MEDIUM)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char count = static_cast<unsigned char>(m_Hardpoints.size());
        // The full-size one-element flag and this low-byte test differ at 257.
        if (count != 1u && !stream.Put(&count, 1u)) return PACKET_ENCODE_OVERFLOW;
    }
    for (std::vector<unsigned short>::const_iterator it = m_Hardpoints.begin(); it != m_Hardpoints.end(); ++it) {
        if (!stream.Put(&*it, 2u)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CFireWeaponPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
    unsigned char count;
    if (SinglePlayer()) {
        if (!stream.Get(&m_TargetPos, 12u)) return m_MarshalError;
        if (!stream.Get(&count, 1u)) return m_MarshalError;
    } else {
        unsigned char flags;
        if (!stream.Get(&flags, 1u)) return m_MarshalError;
        // Native commits its stream pointer on different sides of FSTP for
        // these branches; preserve that ordering even for an FP exception.
        if (!RPCFireGetComponent(stream, m_TargetPos.x, flags, FIRE_WEAPON_X_SMALL, FIRE_WEAPON_X_MEDIUM, false, true)) return m_MarshalError;
        if (!RPCFireGetComponent(stream, m_TargetPos.y, flags, FIRE_WEAPON_Y_SMALL, FIRE_WEAPON_Y_MEDIUM, true, false)) return m_MarshalError;
        if (!RPCFireGetComponent(stream, m_TargetPos.z, flags, FIRE_WEAPON_Z_SMALL, FIRE_WEAPON_Z_MEDIUM, true, false)) return m_MarshalError;
        if ((flags & FIRE_WEAPON_ONE_HARDPOINT) != 0) count = 1u;
        else if (!stream.Get(&count, 1u)) return m_MarshalError;
    }
    for (unsigned int index = 0; index < count; ++index) {
        unsigned short hardpoint;
        if (!stream.Get(&hardpoint, 2u)) return m_MarshalError;
        m_Hardpoints.push_back(hardpoint);
    }
    return stream.Finish(outLength, false);
}

CTractorObjectsPacket::CTractorObjectsPacket()
    : CDAPacket(FLPACKET_COMMON_TRACTOROBJECTS), m_ObjectID(0), m_TractorEquipID(0) {}

unsigned int CTractorObjectsPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b697b0 / RS06c00aa0.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TractorEquipID, 2u)) return PACKET_ENCODE_OVERFLOW;
    const unsigned short count = static_cast<unsigned short>(m_TargetIDs.size());
    if (!stream.Put(&count, 2u)) return PACKET_ENCODE_OVERFLOW;
    // Retail truncates the count to a WORD but emits every element, independently.
    for (std::vector<unsigned int>::const_iterator it = m_TargetIDs.begin(); it != m_TargetIDs.end(); ++it) {
        if (!stream.Put(&*it, 4u)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CTractorObjectsPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_TractorEquipID, 2u)) return m_MarshalError;
    unsigned short count;
    if (!stream.Get(&count, 2u)) return m_MarshalError;
    for (unsigned int index = 0; index < count; ++index) {
        unsigned int targetID;
        if (!stream.Get(&targetID, 4u)) return m_MarshalError;
        m_TargetIDs.push_back(targetID); // Decode appends to existing contents.
    }
    return stream.Finish(outLength, false);
}

CGoTradeLanePacket::CGoTradeLanePacket() : CDAPacket(FLPACKET_COMMON_GOTRADELANE) {}

unsigned int CGoTradeLanePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b68180 / RS06bff470.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TradelaneRing1, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TradelaneRing2, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_MidLane, 1u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CGoTradeLanePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_TradelaneRing1, 4u)) return m_MarshalError;
    if (!stream.Get(&m_TradelaneRing2, 4u)) return m_MarshalError;
    if (!stream.Get(&m_MidLane, 1u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

CJettisonCargoPacket::CJettisonCargoPacket()
    : CDAPacket(FLPACKET_COMMON_JETTISONCARGO), m_ObjectID(0), m_ItemID(0), m_Count(0) {}

unsigned int CJettisonCargoPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b69530 / RS06c00820.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ItemID, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Count, 4u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CJettisonCargoPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_ItemID, 2u)) return m_MarshalError;
    if (!stream.Get(&m_Count, 4u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}
