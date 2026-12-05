// The wire codecs of the CLIENT channel's packet types (channel 3). Compiled into both
// RemoteClient.dll and RemoteServer.dll.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "ClientPacketCodecs.h"
#include "Common/CmnMisc.h" // SUBOBJ_ID_NONE
#include "Port/BitCast.h"

#include <cwchar>
#include <ostream>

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
    const unsigned int byteCount = count * 2;
    m_Description = static_cast<wchar_t*>(::operator new(byteCount, std::nothrow));
    if (byteCount != 0) std::memcpy(m_Description, source, byteCount);
    m_DescriptionCount = count;
}

unsigned int CSaveGamePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b55690 / RS06be3920.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_DescriptionCount, 4)) return PACKET_ENCODE_OVERFLOW;
    if (m_DescriptionCount != 0) {
        const unsigned int byteCount = m_DescriptionCount * 2;
        if (!stream.Reserve(byteCount, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
        stream.PutReserved(m_Description, byteCount);
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CSaveGamePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned int count;
    if (!stream.Get(&count, 4)) return m_MarshalError;
    m_DescriptionCount = count;
    if (m_DescriptionCount != 0) {
        // Retail doubles the count with no bound (RC 06b55862); a count of 0x80000000 or more
        // wraps the byte count, which then passes the room test with a short block. The port
        // fails such a count.
        if (m_DescriptionCount > 0x7fffffff) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        const unsigned int byteCount = m_DescriptionCount * 2;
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_DataSize, 4)) return PACKET_ENCODE_OVERFLOW;
    // Retail sends the pointer DWORD (+0x24) itself, not the pointed-to buffer's bytes.
    if (!stream.Put(&m_Data, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CTradeResponsePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // RC 06b54630 reads m_DataSize bytes into a fresh block (no null test in retail). The RS copy
    // reads one DWORD over the fresh block's pointer, as the encoder writes it.
    unsigned int count;
    if (!stream.Get(&count, 4)) return m_MarshalError;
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

unsigned int CMissionResponsePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b54220 / RS06c02750.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_OfferID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_OfferKind, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Accepted, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CMissionResponsePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned int wireOfferID;
    if (!stream.Get(&wireOfferID, 4)) return m_MarshalError;
    m_OfferID = wireOfferID;
    unsigned long wireOfferKind;
    if (!stream.Get(&wireOfferKind, 4)) return m_MarshalError;
    m_OfferKind = wireOfferKind;
    if (!stream.Get(&m_Accepted, 1)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// Helpers local to this file.
namespace {
template<typename T>
bool RPCWireGetThenStore(RPCWireStream& stream, T& field) {
    T value;
    if (!stream.Get(&value, sizeof(T))) return false;
    field = value;
    return true;
}

bool RPCWireGetVector(CDAPacket& packet, RPCWireStream& stream, Vector& value) {
    if (!stream.Reserve(12, PACKET_DECODE_OVERRUN)) return false;
    // RC06b3a160 / RS06bda4c0: integer moves, no x87.
    std::memcpy(&value.x, packet.MarshalBuffer(), sizeof(value.x));
    std::memcpy(&value.y, packet.MarshalBuffer() + 4, sizeof(value.y));
    std::memcpy(&value.z, packet.MarshalBuffer() + 8, sizeof(value.z));
    stream.CommitReadPointer(12);
    return true;
}
} // namespace

unsigned int CRequestCollisionGroupsPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b5a830 / RS06c078c0: a nonzero helper result is returned unchanged.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned int result = RPCWireEncodeCollisionGroups(stream, m_Groups);
    if (result != 0) return result;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestCollisionGroupsPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Field_0x00, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x04, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x08, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x0c, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x10, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!RPCWirePutVector(stream, Field_0x14)) return PACKET_ENCODE_OVERFLOW;
    if (!RPCWirePutVector(stream, Field_0x20)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Reserve(16, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    // W/X/Y/Z as integer DWORDs (06b39ec0).
    unsigned int quaternionBits[4];
    quaternionBits[0] = BitCast<unsigned int>(m_Orientation.w);
    quaternionBits[1] = BitCast<unsigned int>(m_Orientation.x);
    quaternionBits[2] = BitCast<unsigned int>(m_Orientation.y);
    quaternionBits[3] = BitCast<unsigned int>(m_Orientation.z);
    stream.PutReserved(quaternionBits, 16);
    if (!stream.Put(&Field_0x3c, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_WideCount, 4)) return PACKET_ENCODE_OVERFLOW;
    if (m_WideCount != 0) {
        const unsigned int width = m_WideCount * 2;
        if (!stream.Reserve(width, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
        // The unsigned multiply may wrap to zero, as in retail; nothing is copied then.
        stream.PutReserved(m_WideData, width);
    }
    if (!stream.Put(&m_DataSizeA, 4)) return PACKET_ENCODE_OVERFLOW;
    if (m_DataSizeA != 0) {
        if (!stream.PutBlock(m_DataA, m_DataSizeA)) return PACKET_ENCODE_OVERFLOW;
    }
    if (!stream.Put(&m_DataSizeB, 4)) return PACKET_ENCODE_OVERFLOW;
    if (m_DataSizeB != 0) {
        if (!stream.PutBlock(m_DataB, m_DataSizeB)) return PACKET_ENCODE_OVERFLOW;
    }
    if (!stream.Put(&Field_0x50, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x54, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x58, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x5c, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ArrayCount, 4)) return PACKET_ENCODE_OVERFLOW;
    if (m_ArrayCount != 0) {
        const unsigned int width = m_ArrayCount * 4;
        if (!stream.Reserve(width, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
        stream.PutReserved(m_ArrayData, width);
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugCreateShipPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, Field_0x00)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x04)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x08)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x0c)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x10)) return m_MarshalError;
    if (!RPCWireGetVector(*this, stream, Field_0x14)) return m_MarshalError;
    if (!RPCWireGetVector(*this, stream, Field_0x20)) return m_MarshalError;
    if (!stream.Reserve(16, PACKET_DECODE_OVERRUN)) return m_MarshalError;
    std::memcpy(&m_Orientation.w, MarshalBuffer(), sizeof(m_Orientation.w));
    std::memcpy(&m_Orientation.x, MarshalBuffer() + 4, sizeof(m_Orientation.x));
    std::memcpy(&m_Orientation.y, MarshalBuffer() + 8, sizeof(m_Orientation.y));
    std::memcpy(&m_Orientation.z, MarshalBuffer() + 12, sizeof(m_Orientation.z));
    stream.CommitReadPointer(16);
    if (!RPCWireGetThenStore(stream, Field_0x3c)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_WideCount)) return m_MarshalError;
    if (m_WideCount != 0) {
        // Retail doubles the count with no bound (RC 06b58a6e); a count of 0x80000000 or more
        // wraps the byte count, which then passes the room test with a short block. The port
        // fails such a count.
        if (m_WideCount > 0x7fffffff) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        const unsigned int width = m_WideCount * 2;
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
    if (!stream.Get(&Field_0x50, 4)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x54)) return m_MarshalError;
    if (!stream.Get(&Field_0x58, 4)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x5c)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_ArrayCount)) return m_MarshalError;
    if (m_ArrayCount != 0) {
        // Retail multiplies the count by 4 with no bound (RC 06b58d21); a count of 0x40000000
        // or more wraps the byte count the same way. The port fails such a count.
        if (m_ArrayCount > 0x3fffffff) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        const unsigned int width = m_ArrayCount * 4;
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_DataSize, 4)) return PACKET_ENCODE_OVERFLOW;
    // Retail rereads the size after the prefix store and reserves the body unconditionally
    // (a zero size copies nothing).
    if (!stream.Reserve(m_DataSize, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    stream.PutReserved(m_Data, m_DataSize);
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugLoadSystemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Field_0x00, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x04, 2)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugDestroyObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, Field_0x00)) return m_MarshalError;
    if (!stream.Get(&Field_0x04, 2)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CDebugConsolePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b59a00 / RS06c07360: the command is a fixed 0x80-byte block.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Field_0x00, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_Command, sizeof(m_Command))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugConsolePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Field_0x00, 4)) return m_MarshalError;
    if (!stream.Get(m_Command, sizeof(m_Command))) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CDebugRelocateShipPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b59760 / RS06c070c0.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Field_0x00, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!RPCWirePutVector(stream, m_Position)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugRelocateShipPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Field_0x00, 4)) return m_MarshalError;
    if (!RPCWireGetVector(*this, stream, m_Position)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CDebugFreeSystemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b591b0 / RS06c06b10.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugFreeSystemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ProjectileArchID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_AttackerID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!RPCWirePutVector(stream, m_HitPosition)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CMunitionCollisionPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TargetObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TargetSubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_Damage)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CObjectCollisionPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, m_ObjectID)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_SubObjID)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_TargetObjectID)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_TargetSubObjID)) return m_MarshalError;
    if (!stream.Get(&m_Damage, 4)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CMineAsteroidPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b53c60 / RS06c02190.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_SystemID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!RPCWirePutVector(stream, m_Position)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_LootID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SecondaryLoot, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Quantity, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CMineAsteroidPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_SystemID, 4)) return m_MarshalError;
    if (!RPCWireGetVector(*this, stream, m_Position)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_LootID)) return m_MarshalError;
    if (!stream.Get(&m_SecondaryLoot, 4)) return m_MarshalError;
    if (!stream.Get(&m_Quantity, 4)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CSetManeuverPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    const unsigned int* fields[3] = { &m_ShipFrom, &m_ObjectID, &m_Flag };
    return RPCWireEncodeDwords(*this, fields, 3, bufferHolder, capacity, outLength);
}

unsigned int CSetManeuverPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    unsigned int* fields[3] = { &m_ShipFrom, &m_ObjectID, &m_Flag };
    return RPCWireDecodeDwords(*this, fields, 3, buffer, size, outLength);
}

unsigned int CRequestEventPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b59f60 / RS06bf2440.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_EventType, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ShipID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TargetID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SecondID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Flag, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestEventPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, m_EventType)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_ShipID)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_TargetID)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_SecondID)) return m_MarshalError;
    if (!stream.Get(&m_Flag, 1)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CRequestCancelPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b5a280 / RS06bf2760.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_EventType, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ShipID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TargetID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x0c, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestCancelPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, m_EventType)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_ShipID)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_TargetID)) return m_MarshalError;
    if (!stream.Get(&Field_0x0c, 1)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CBadlandsObjectCollisionPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b53690 / RS06c01bc0.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_BadLandsObjID, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CBadlandsObjectCollisionPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, m_ObjectID)) return m_MarshalError;
    if (!RPCWireGetThenStore(stream, m_SubObjID)) return m_MarshalError;
    if (!stream.Get(&m_BadLandsObjID, 4)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CRequestInvincibilityPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ShipID, 4)) return m_MarshalError;
    if (!stream.Get(&m_Reason, 1)) return m_MarshalError;
    if (!stream.Get(&m_Invincible, 1)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CRequestInvincibilityPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b5b150 / RS06c081e0.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ShipID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Reason, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Invincible, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestUseItemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
    if (!stream.Get(&m_ItemID, 2)) return m_MarshalError;
    if (!stream.Get(&m_Count, 2)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CRequestUseItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b5ae70 / RS06c07f00.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ItemID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Count, 2)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestRemoveItemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_EquipID, 4)) return m_MarshalError;
    if (!stream.Get(&m_Count, 4)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CRequestRemoveItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b52590 / RS06c01400: failure returns 0x16 without rewriting the sticky m_MarshalError.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_EquipID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Count, 4)) return PACKET_ENCODE_OVERFLOW;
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&selector, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Count, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_Health)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Mounted, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_HardpointSize, 4)) return PACKET_ENCODE_OVERFLOW;
    if (m_HardpointSize != 0 && !stream.PutBlock(m_Hardpoint, m_HardpointSize)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CItemChangePacketBase::DecodeFields(unsigned int& selector,
    const unsigned char* buffer, unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&selector, 4)) return m_MarshalError;
    if (!stream.Get(&m_Count, 4)) return m_MarshalError;
    if (!stream.Get(&m_Health, 4)) return m_MarshalError;
    if (!stream.Get(&m_Mounted, 1)) return m_MarshalError;
    if (!stream.Get(&m_HardpointSize, 4)) return m_MarshalError;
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Full, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CClientInfoRequestPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ID, 4)) return m_MarshalError;
    if (!stream.Get(&m_Full, 1)) return m_MarshalError;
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
    m_CharacterID.m_Buffer[0] = '\0';
}

unsigned int CCharacterIDPacketBase::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b56560 / RS06c03f80 (SELECTCHARACTER) and RC06b562a0 / RS06c03cd0.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned short length = (unsigned short)(
        std::strlen(m_CharacterID.m_Buffer));
    if (!stream.Put(&length, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_CharacterID.m_Buffer, length)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CCharacterIDPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned short length;
    if (!stream.Get(&length, 2)) return m_MarshalError;
    // The RC body's explicit error (the RS copy has no bound); the prefix pointer is committed
    // already, m_MarshalError remains zero and the body length is not reserved.
    if (length >= 0x200u) return 0x4a;
    if (!stream.Get(m_CharacterID.m_Buffer, length)) return m_MarshalError;
    m_CharacterID.m_Buffer[length] = '\0';
    return stream.Finish(outLength, false);
}

// Helpers local to this file.
namespace
{
    // These string helpers return an error without writing m_MarshalError. Their
    // strict capacity comparison and delayed pointer commit differ from scalar IO.
    unsigned int RPCEncodeWideString(CDAPacket& packet, const wchar_t* value) {
        unsigned char* destination = packet.MarshalBuffer();
        packet.m_MarshalCursor += 2;
        if (packet.m_MarshalCursor >= packet.m_MarshalLimit) return PACKET_ENCODE_OVERFLOW;
        const unsigned short length = (unsigned short)std::wcslen(value);
        std::memcpy(destination, &length, sizeof(length));
        const unsigned int byteCount = (unsigned int)length * 2;
        packet.m_MarshalCursor += byteCount;
        destination += 2;
        if (packet.m_MarshalCursor >= packet.m_MarshalLimit) return PACKET_ENCODE_OVERFLOW;
        std::memcpy(destination, value, byteCount);
        packet.SetMarshalBuffer(destination + byteCount);
        return 0;
    }

    unsigned int RPCDecodeWideString(CDAPacket& packet, wchar_t** value) {
        unsigned char* source = packet.MarshalBuffer();
        packet.m_MarshalCursor += 2;
        if (packet.m_MarshalCursor >= packet.m_MarshalLimit) return PACKET_DECODE_OVERRUN;
        unsigned short length;
        std::memcpy(&length, source, sizeof(length));
        source += 2;
        const unsigned int byteCount = (unsigned int)length * 2;
        packet.m_MarshalCursor += byteCount;
        if (packet.m_MarshalCursor >= packet.m_MarshalLimit) return PACKET_DECODE_OVERRUN;
        *value = nullptr;
        // A zero-length value leaves the input pointer untouched.
        if (length == 0)
            return 0;
        *value = static_cast<wchar_t*>(::operator new(byteCount + 2, std::nothrow));
        // Native has no OOM branch.
        std::memcpy(*value, source, byteCount);
        (*value)[length] = L'\0';
        packet.SetMarshalBuffer(source + byteCount);
        return 0;
    }
} // namespace

unsigned int CCreateNewCharacterPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b55eb0 / RS06c038b0.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (RPCEncodeWideString(*this, m_Name) != 0) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_FactionID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_BaseID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_PackageID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_PilotID, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CCreateNewCharacterPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    wchar_t* decodedName;
    if (RPCDecodeWideString(*this, &decodedName) != 0) return PACKET_DECODE_OVERRUN;
    if (decodedName != nullptr) {
        // RC 06b560ac: at most 24 characters, the last one 0 (SCreateCharacterInfo::Name). The RS
        // copy uses an unbounded wcscpy.
        std::wcsncpy(m_Name, decodedName, 24);
        m_Name[23] = L'\0';
        ::operator delete(decodedName);
    }
    if (!stream.Get(&m_FactionID, 4)) return m_MarshalError;
    if (!stream.Get(&m_BaseID, 4)) return m_MarshalError;
    if (!stream.Get(&m_PackageID, 4)) return m_MarshalError;
    if (!stream.Get(&m_PilotID, 4)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

void CCharacterIDPacketBase::Dump(std::ostream& out) const {
    out << "   Character: " << m_CharacterID.m_Buffer << "\n";
}

void CCreateNewCharacterPacket::Dump(std::ostream& out) const {
    // Retail (both DLLs) inserts the name's address via operator<<(const void*), not its text.
    out << "   Name: " << static_cast<const void*>(m_Name)
        << "   Fac: " << m_FactionID << "   Base: " << m_BaseID
        << "   Pkg: " << m_PackageID << "   Pilot: " << m_PilotID << "\n";
}

// CLIENT_LOGIN: the native constructor leaves both string buffers and the creation byte
// uninitialized.
CClientLoginPacket::CClientLoginPacket() : CDAPacket(FLPACKET_CLIENT_LOGIN) {}

unsigned int CClientLoginPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b56850 / RS06c04260.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_CreateFlag, 1)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char accountLength = (unsigned char)std::wcslen(m_AccountName);
    const unsigned char passwordLength = (unsigned char)std::wcslen(m_Password);
    if (!stream.Put(&accountLength, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&passwordLength, 1)) return PACKET_ENCODE_OVERFLOW;
    if (accountLength != 0) {
        // This mutation precedes the account-buffer capacity check in retail.
        _wcslwr(m_AccountName);
        if (!stream.PutBlock(m_AccountName, (unsigned int)accountLength * 2)) return PACKET_ENCODE_OVERFLOW;
    }
    if (passwordLength != 0) {
        if (!stream.PutBlock(m_Password, (unsigned int)passwordLength * 2)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CClientLoginPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // Clears the two strings and m_CreateFlag (the original also clears the alignment byte
    // after it).
    std::memset(m_AccountName, 0, sizeof(m_AccountName));
    std::memset(m_Password, 0, sizeof(m_Password));
    m_CreateFlag = 0;
    if (!stream.Get(&m_CreateFlag, 1)) return m_MarshalError;
    unsigned char accountLength;
    unsigned char passwordLength;
    if (!stream.Get(&accountLength, 1)) return m_MarshalError;
    if (!stream.Get(&passwordLength, 1)) return m_MarshalError;
    if (accountLength != 0) {
        if (!stream.Get(m_AccountName, (unsigned int)accountLength * 2)) return m_MarshalError;
        m_AccountName[accountLength] = L'\0';
    }
    if (passwordLength != 0) {
        if (!stream.Get(m_Password, (unsigned int)passwordLength * 2)) return m_MarshalError;
        m_Password[passwordLength] = L'\0';
    }
    return stream.Finish(outLength, false);
}

void CClientLoginPacket::Dump(std::ostream& out) const {
    out << "   Account: " << static_cast<const void*>(m_AccountName) << "\n";
}
