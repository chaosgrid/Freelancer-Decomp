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
    : CDAPacket(FLPACKET_CLIENT_SAVEGAME), Description(nullptr), DescriptionCount(0) {
    // Native writes only PickedCharacter.Buffer[0] (RC 06b48810); canonical CHARACTER_ID also
    // initializes its unused tail. Retail leaves m_Description and its count as the heap block
    // held them, and a count of 0 on the wire never writes them before the destructor frees
    // m_Description (RC 06b55660); the port starts both at zero.
}

CSaveGamePacket::~CSaveGamePacket() {
    if (Description != nullptr) ::operator delete(Description);
}

void CSaveGamePacket::CopyDescription(const wchar_t* source, unsigned int count) {
    if (count == 0 || source == nullptr) return;
    const unsigned int byteCount = count * 2;
    Description = static_cast<wchar_t*>(::operator new(byteCount, std::nothrow));
    if (byteCount != 0) std::memcpy(Description, source, byteCount);
    DescriptionCount = count;
}

unsigned int CSaveGamePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b55690 / RS06be3920.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&DescriptionCount, 4)) return PACKET_ENCODE_OVERFLOW;
    if (DescriptionCount != 0) {
        const unsigned int byteCount = DescriptionCount * 2;
        if (!stream.Reserve(byteCount, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
        stream.PutReserved(Description, byteCount);
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CSaveGamePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned int count;
    if (!stream.Get(&count, 4)) return MarshalError;
    DescriptionCount = count;
    if (DescriptionCount != 0) {
        // Retail doubles the count with no bound (RC 06b55862); a count of 0x80000000 or more
        // wraps the byte count, which then passes the room test with a short block. The port
        // fails such a count.
        if (DescriptionCount > 0x7fffffff) {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        const unsigned int byteCount = DescriptionCount * 2;
        // RC preflights without committing cursor and returns 5 on a failed allocation; RS
        // allocates before bounds and has no null test in retail. The port follows RC.
        if (!RPCWireFits(*this, byteCount)) {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        Description = static_cast<wchar_t*>(::operator new(byteCount, std::nothrow));
        if (Description == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(Description, byteCount)) return MarshalError;
    }
    return stream.Finish(outLength, false);
}

CTradeResponsePacket::CTradeResponsePacket()
    : CDAPacket(FLPACKET_CLIENT_TRADERESPONSE), DataSize(0), Data(nullptr) {}

CTradeResponsePacket::~CTradeResponsePacket() {
    // Retail frees m_Data without a null test and then clears the pointer (RC 06b544a0,
    // RS 06be35f0).
    ::operator delete(Data);
    Data = nullptr;
}

void CTradeResponsePacket::CopyData(const unsigned char* source, unsigned int size) {
    Data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
    if (size != 0) std::memcpy(Data, source, size);
    DataSize = size;
}

unsigned int CTradeResponsePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b54510 / RS06be3660.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&DataSize, 4)) return PACKET_ENCODE_OVERFLOW;
    // Retail sends the pointer DWORD (+0x24) itself, not the pointed-to buffer's bytes.
    if (!stream.Put(&Data, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CTradeResponsePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // RC 06b54630 reads m_DataSize bytes into a fresh block (no null test in retail). The RS copy
    // reads one DWORD over the fresh block's pointer, as the encoder writes it.
    unsigned int count;
    if (!stream.Get(&count, 4)) return MarshalError;
    DataSize = count;
    if (!RPCWireFits(*this, DataSize)) {
        MarshalError = PACKET_DECODE_OVERRUN;
        return MarshalError;
    }
    Data = static_cast<unsigned char*>(::operator new(DataSize, std::nothrow));
    if (Data == nullptr) return PACKET_NO_MEMORY;
    if (!stream.Get(Data, DataSize)) return MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CMissionResponsePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b54220 / RS06c02750.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&OfferID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&OfferKind, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Accepted, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CMissionResponsePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned int wireOfferID;
    if (!stream.Get(&wireOfferID, 4)) return MarshalError;
    OfferID = wireOfferID;
    unsigned long wireOfferKind;
    if (!stream.Get(&wireOfferKind, 4)) return MarshalError;
    OfferKind = wireOfferKind;
    if (!stream.Get(&Accepted, 1)) return MarshalError;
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
    const unsigned int result = RPCWireEncodeCollisionGroups(stream, Groups);
    if (result != 0) return result;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestCollisionGroupsPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    const unsigned int result = RPCWireDecodeCollisionGroups(*this, stream, Groups);
    if (result != 0) return result;
    return stream.Finish(outLength, false);
}

CDebugCreateShipPacket::CDebugCreateShipPacket()
    : CDAPacket(FLPACKET_CLIENT_DBGCREATESHIP), Field_0x14{0.0f, 0.0f, 0.0f},
      Field_0x20{0.0f, 0.0f, 0.0f}, Orientation{1.0f, 0.0f, 0.0f, 0.0f},
      Field_0x3c(0), WideData(nullptr), WideCount(0), DataA(nullptr), DataSizeA(0),
      DataB(nullptr), DataSizeB(0), Field_0x50(0), Field_0x54(0), Field_0x58(0),
      Field_0x5c(0), ArrayCount(0), ArrayData(nullptr) {}

CDebugCreateShipPacket::~CDebugCreateShipPacket() {
    if (WideData != nullptr) ::operator delete(WideData);
    if (DataA != nullptr) ::operator delete(DataA);
    if (DataB != nullptr) ::operator delete(DataB);
    if (ArrayData != nullptr) ::operator delete(ArrayData);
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
    quaternionBits[0] = BitCast<unsigned int>(Orientation.w);
    quaternionBits[1] = BitCast<unsigned int>(Orientation.x);
    quaternionBits[2] = BitCast<unsigned int>(Orientation.y);
    quaternionBits[3] = BitCast<unsigned int>(Orientation.z);
    stream.PutReserved(quaternionBits, 16);
    if (!stream.Put(&Field_0x3c, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&WideCount, 4)) return PACKET_ENCODE_OVERFLOW;
    if (WideCount != 0) {
        const unsigned int width = WideCount * 2;
        if (!stream.Reserve(width, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
        // The unsigned multiply may wrap to zero, as in retail; nothing is copied then.
        stream.PutReserved(WideData, width);
    }
    if (!stream.Put(&DataSizeA, 4)) return PACKET_ENCODE_OVERFLOW;
    if (DataSizeA != 0) {
        if (!stream.PutBlock(DataA, DataSizeA)) return PACKET_ENCODE_OVERFLOW;
    }
    if (!stream.Put(&DataSizeB, 4)) return PACKET_ENCODE_OVERFLOW;
    if (DataSizeB != 0) {
        if (!stream.PutBlock(DataB, DataSizeB)) return PACKET_ENCODE_OVERFLOW;
    }
    if (!stream.Put(&Field_0x50, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x54, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x58, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x5c, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ArrayCount, 4)) return PACKET_ENCODE_OVERFLOW;
    if (ArrayCount != 0) {
        const unsigned int width = ArrayCount * 4;
        if (!stream.Reserve(width, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
        stream.PutReserved(ArrayData, width);
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugCreateShipPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, Field_0x00)) return MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x04)) return MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x08)) return MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x0c)) return MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x10)) return MarshalError;
    if (!RPCWireGetVector(*this, stream, Field_0x14)) return MarshalError;
    if (!RPCWireGetVector(*this, stream, Field_0x20)) return MarshalError;
    if (!stream.Reserve(16, PACKET_DECODE_OVERRUN)) return MarshalError;
    std::memcpy(&Orientation.w, MarshalBuffer(), sizeof(Orientation.w));
    std::memcpy(&Orientation.x, MarshalBuffer() + 4, sizeof(Orientation.x));
    std::memcpy(&Orientation.y, MarshalBuffer() + 8, sizeof(Orientation.y));
    std::memcpy(&Orientation.z, MarshalBuffer() + 12, sizeof(Orientation.z));
    stream.CommitReadPointer(16);
    if (!RPCWireGetThenStore(stream, Field_0x3c)) return MarshalError;
    if (!RPCWireGetThenStore(stream, WideCount)) return MarshalError;
    if (WideCount != 0) {
        // Retail doubles the count with no bound (RC 06b58a6e); a count of 0x80000000 or more
        // wraps the byte count, which then passes the room test with a short block. The port
        // fails such a count.
        if (WideCount > 0x7fffffff) {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        const unsigned int width = WideCount * 2;
        // RC has a noncommitting preflight before allocation; RS allocates first in retail. The
        // port tests the room before allocating in both builds.
        if (!RPCWireFits(*this, width)) {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        WideData = static_cast<wchar_t*>(::operator new(width, std::nothrow));
        if (!stream.Reserve(width, PACKET_DECODE_OVERRUN)) return MarshalError;
        if (width != 0) std::memcpy(WideData, MarshalBuffer(), width);
        stream.CommitReadPointer(width);
    }
    if (!RPCWireGetThenStore(stream, DataSizeA)) return MarshalError;
    if (DataSizeA != 0) {
        if (!RPCWireFits(*this, DataSizeA)) {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        DataA = static_cast<unsigned char*>(::operator new(DataSizeA, std::nothrow));
        if (!stream.Reserve(DataSizeA, PACKET_DECODE_OVERRUN)) return MarshalError;
        std::memcpy(DataA, MarshalBuffer(), DataSizeA);
        stream.CommitReadPointer(DataSizeA);
    }
    if (!RPCWireGetThenStore(stream, DataSizeB)) return MarshalError;
    if (DataSizeB != 0) {
        if (!RPCWireFits(*this, DataSizeB)) {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        DataB = static_cast<unsigned char*>(::operator new(DataSizeB, std::nothrow));
        if (!stream.Reserve(DataSizeB, PACKET_DECODE_OVERRUN)) return MarshalError;
        std::memcpy(DataB, MarshalBuffer(), DataSizeB);
        stream.CommitReadPointer(DataSizeB);
    }
    // Native alternates store-before-pointer and pointer-before-store here.
    if (!stream.Get(&Field_0x50, 4)) return MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x54)) return MarshalError;
    if (!stream.Get(&Field_0x58, 4)) return MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x5c)) return MarshalError;
    if (!RPCWireGetThenStore(stream, ArrayCount)) return MarshalError;
    if (ArrayCount != 0) {
        // Retail multiplies the count by 4 with no bound (RC 06b58d21); a count of 0x40000000
        // or more wraps the byte count the same way. The port fails such a count.
        if (ArrayCount > 0x3fffffff) {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        const unsigned int width = ArrayCount * 4;
        if (!RPCWireFits(*this, width)) {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        ArrayData = static_cast<unsigned int*>(::operator new(width, std::nothrow));
        if (!stream.Reserve(width, PACKET_DECODE_OVERRUN)) return MarshalError;
        if (width != 0) std::memcpy(ArrayData, MarshalBuffer(), width);
        stream.CommitReadPointer(width);
    }
    return stream.Finish(outLength, false);
}

CDebugLoadSystemPacket::CDebugLoadSystemPacket()
    : CDAPacket(FLPACKET_CLIENT_DBGLOADSYSTEM), Data(nullptr), DataSize(0) {}

CDebugLoadSystemPacket::~CDebugLoadSystemPacket() {
    if (Data != nullptr) ::operator delete(Data);
}

unsigned int CDebugLoadSystemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b58e80 / RS06c06800.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&DataSize, 4)) return PACKET_ENCODE_OVERFLOW;
    // Retail rereads the size after the prefix store and reserves the body unconditionally
    // (a zero size copies nothing).
    if (!stream.Reserve(DataSize, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    stream.PutReserved(Data, DataSize);
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugLoadSystemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, DataSize)) return MarshalError;
    if (DataSize != 0) {
        // RC checks the body without committing its cursor; RS allocates first in retail.
        // Neither decoder has an OOM-return guard. The port tests the room before allocating in
        // both builds.
        if (!RPCWireFits(*this, DataSize)) {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        Data = static_cast<char*>(::operator new(DataSize, std::nothrow));
        if (!stream.Reserve(DataSize, PACKET_DECODE_OVERRUN)) return MarshalError;
        std::memcpy(Data, MarshalBuffer(), DataSize);
        stream.CommitReadPointer(DataSize);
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
    if (!RPCWireGetThenStore(stream, Field_0x00)) return MarshalError;
    if (!stream.Get(&Field_0x04, 2)) return MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CDebugConsolePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b59a00 / RS06c07360: the command is a fixed 0x80-byte block.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Field_0x00, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(Command, sizeof(Command))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugConsolePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Field_0x00, 4)) return MarshalError;
    if (!stream.Get(Command, sizeof(Command))) return MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CDebugRelocateShipPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b59760 / RS06c070c0.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Field_0x00, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!RPCWirePutVector(stream, Position)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugRelocateShipPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Field_0x00, 4)) return MarshalError;
    if (!RPCWireGetVector(*this, stream, Position)) return MarshalError;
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
    : CDAPacket(FLPACKET_CLIENT_MUNCOLLISION), ProjectileArchID(0), AttackerID(0), ObjectID(0),
      SubObjID(SUBOBJ_ID_NONE), HitPosition{0.0f, 0.0f, 0.0f} {}

CObjectCollisionPacket::CObjectCollisionPacket()
    : CDAPacket(FLPACKET_CLIENT_OBJCOLLISION), TargetObjectID(0), TargetSubObjID(0), ObjectID(0),
      SubObjID(0), Damage(0.0f) {}

CBadlandsObjectCollisionPacket::CBadlandsObjectCollisionPacket()
    : CDAPacket(FLPACKET_CLIENT_BADLANDSOBJCOLLISION), BadLandsObjID(0), SubObjID(0), ObjectID(0) {}

CMineAsteroidPacket::CMineAsteroidPacket()
    : CDAPacket(FLPACKET_CLIENT_MINEASTEROID), Position{0.0f, 0.0f, 0.0f} {}

CSetManeuverPacket::CSetManeuverPacket()
    : CDAPacket(FLPACKET_CLIENT_SETMANEUVER), ShipFrom(0), ObjectID(0), ManeuverID(0) {}

CRequestEventPacket::CRequestEventPacket() : CDAPacket(FLPACKET_CLIENT_REQUEST_EVENT) {}
CRequestCancelPacket::CRequestCancelPacket() : CDAPacket(FLPACKET_CLIENT_REQUEST_CANCEL) {}

unsigned int CMunitionCollisionPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b532f0 / RS06c01820.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ProjectileArchID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&AttackerID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&SubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!RPCWirePutVector(stream, HitPosition)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CMunitionCollisionPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, ProjectileArchID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, AttackerID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, ObjectID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, SubObjID)) return MarshalError;
    if (!RPCWireGetVector(*this, stream, HitPosition)) return MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CObjectCollisionPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b53910 / RS06c01e40.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&SubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TargetObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TargetSubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(Damage)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CObjectCollisionPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, ObjectID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, SubObjID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, TargetObjectID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, TargetSubObjID)) return MarshalError;
    if (!stream.Get(&Damage, 4)) return MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CMineAsteroidPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b53c60 / RS06c02190.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&SystemID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!RPCWirePutVector(stream, Position)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&LootID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&SecondaryLoot, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Quantity, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CMineAsteroidPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&SystemID, 4)) return MarshalError;
    if (!RPCWireGetVector(*this, stream, Position)) return MarshalError;
    if (!RPCWireGetThenStore(stream, LootID)) return MarshalError;
    if (!stream.Get(&SecondaryLoot, 4)) return MarshalError;
    if (!stream.Get(&Quantity, 4)) return MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CSetManeuverPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    const unsigned int* fields[3] = { &ShipFrom, &ObjectID, &ManeuverID };
    return RPCWireEncodeDwords(*this, fields, 3, bufferHolder, capacity, outLength);
}

unsigned int CSetManeuverPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    unsigned int* fields[3] = { &ShipFrom, &ObjectID, &ManeuverID };
    return RPCWireDecodeDwords(*this, fields, 3, buffer, size, outLength);
}

unsigned int CRequestEventPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b59f60 / RS06bf2440.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&EventType, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ShipID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TargetID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&SecondID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Flag, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestEventPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, EventType)) return MarshalError;
    if (!RPCWireGetThenStore(stream, ShipID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, TargetID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, SecondID)) return MarshalError;
    if (!stream.Get(&Flag, 1)) return MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CRequestCancelPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b5a280 / RS06bf2760.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&EventType, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ShipID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TargetID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x0c, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestCancelPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, EventType)) return MarshalError;
    if (!RPCWireGetThenStore(stream, ShipID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, TargetID)) return MarshalError;
    if (!stream.Get(&Field_0x0c, 1)) return MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CBadlandsObjectCollisionPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b53690 / RS06c01bc0.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&SubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&BadLandsObjID, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CBadlandsObjectCollisionPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, ObjectID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, SubObjID)) return MarshalError;
    if (!stream.Get(&BadLandsObjID, 4)) return MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CRequestInvincibilityPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ShipID, 4)) return MarshalError;
    if (!stream.Get(&Reason, 1)) return MarshalError;
    if (!stream.Get(&Invincible, 1)) return MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CRequestInvincibilityPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b5b150 / RS06c081e0.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ShipID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Reason, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Invincible, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestUseItemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, 4)) return MarshalError;
    if (!stream.Get(&ItemID, 2)) return MarshalError;
    if (!stream.Get(&Count, 2)) return MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CRequestUseItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b5ae70 / RS06c07f00.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ItemID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Count, 2)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestRemoveItemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&EquipID, 4)) return MarshalError;
    if (!stream.Get(&Count, 4)) return MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CRequestRemoveItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b52590 / RS06c01400: failure returns 0x16 without rewriting the sticky marshalError.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&EquipID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Count, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

CRequestInvincibilityPacket::CRequestInvincibilityPacket()
    : CDAPacket(FLPACKET_CLIENT_REQINVINCIBILITY), ShipID(0), Reason(0), Invincible(0) {}

CRequestUseItemPacket::CRequestUseItemPacket()
    : CDAPacket(FLPACKET_CLIENT_REQUEST_USE_ITEM), ObjectID(0), ItemID(0), Count(0) {}

CRequestRemoveItemPacket::CRequestRemoveItemPacket()
    : CDAPacket(FLPACKET_CLIENT_REQREMOVEITEM), EquipID(0), Count(-1) {}

CItemChangePacketBase::CItemChangePacketBase(unsigned int packetTypeID)
    : CDAPacket(packetTypeID), Count(0), Health(0.0f), Mounted(0),
      HardpointSize(0), Hardpoint(nullptr) {}

CItemChangePacketBase::~CItemChangePacketBase() {
    if (Hardpoint != nullptr) ::operator delete(Hardpoint);
}

void CItemChangePacketBase::CopyHardpoint(const void* data, unsigned int size) {
    if (size == 0 || data == nullptr)
        return;
    // Replacing an existing pointer without freeing it is native behavior.
    Hardpoint = static_cast<char*>(::operator new(size, std::nothrow));
    std::memcpy(Hardpoint, data, size);
    HardpointSize = size;
}

unsigned int CItemChangePacketBase::EncodeFields(const unsigned int& selector,
    unsigned char** bufferHolder, unsigned int capacity, unsigned int* outLength) {
    // RC06b52820 / RS06be2d50 (ADDITEM) and RC06b52cc0 / RS06be31e0 (MODIFYITEM).
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&selector, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Count, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(Health)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Mounted, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&HardpointSize, 4)) return PACKET_ENCODE_OVERFLOW;
    if (HardpointSize != 0 && !stream.PutBlock(Hardpoint, HardpointSize)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CItemChangePacketBase::DecodeFields(unsigned int& selector,
    const unsigned char* buffer, unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&selector, 4)) return MarshalError;
    if (!stream.Get(&Count, 4)) return MarshalError;
    if (!stream.Get(&Health, 4)) return MarshalError;
    if (!stream.Get(&Mounted, 1)) return MarshalError;
    if (!stream.Get(&HardpointSize, 4)) return MarshalError;
    if (HardpointSize != 0) {
        // Retail takes any 32-bit size; Server.dll interns the name (StringAlloc). The port fails
        // a hardpoint block above RPC_HARDPOINT_MAX_SIZE.
        if (HardpointSize > RPC_HARDPOINT_MAX_SIZE) {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        // RC's preflight does not commit the body cursor. RS allocates before the bounds
        // check and has no allocation-failure return, in retail. The port follows RC.
        if (!RPCWireFits(*this, HardpointSize)) {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        Hardpoint = static_cast<char*>(::operator new(HardpointSize, std::nothrow));
        if (Hardpoint == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(Hardpoint, HardpointSize)) return MarshalError;
        // Retail hands the block on as a C string without a terminator test (Server.dll's
        // ReqAddItem / ReqModifyItem StringAlloc it); the port refuses one whose last byte is
        // not 0.
        if (Hardpoint[HardpointSize - 1] != '\0') {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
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
    if (!stream.Put(&ID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Full, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CClientInfoRequestPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ID, 4)) return MarshalError;
    if (!stream.Get(&Full, 1)) return MarshalError;
    return stream.Finish(outLength, false);
}

void CRequestLaunchPacket::Dump(std::ostream& out) const {
    out << "   Object ID: " << Value << "\n";
}

CCreateNewCharacterPacket::CCreateNewCharacterPacket()
    : CDAPacket(FLPACKET_CLIENT_CREATENEWCHAR) {
    // Retail (RC 06b48a40) leaves the name as the heap block held it, and a name of length 0
    // on the wire never writes it before the dispatcher copies it with wcscpy; the port
    // starts it empty.
    Name[0] = L'\0';
}

CCharacterIDPacketBase::CCharacterIDPacketBase(unsigned int id)
    : CDAPacket(id) {
    // Native sets only Buffer[0]; the port's CHARACTER_ID also initializes the unused tail,
    // which the strlen-based wire body never reaches.
    CharID.Buffer[0] = '\0';
}

unsigned int CCharacterIDPacketBase::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b56560 / RS06c03f80 (SELECTCHARACTER) and RC06b562a0 / RS06c03cd0.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned short length = (unsigned short)(
        std::strlen(CharID.Buffer));
    if (!stream.Put(&length, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(CharID.Buffer, length)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CCharacterIDPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned short length;
    if (!stream.Get(&length, 2)) return MarshalError;
    // The RC body's explicit error (the RS copy has no bound); the prefix pointer is committed
    // already, marshalError remains zero and the body length is not reserved.
    if (length >= 0x200u) return 0x4a;
    if (!stream.Get(CharID.Buffer, length)) return MarshalError;
    CharID.Buffer[length] = '\0';
    return stream.Finish(outLength, false);
}

// Helpers local to this file.
namespace
{
    // These string helpers return an error without writing marshalError. Their
    // strict capacity comparison and delayed pointer commit differ from scalar IO.
    unsigned int RPCEncodeWideString(CDAPacket& packet, const wchar_t* value) {
        unsigned char* destination = packet.MarshalBuffer();
        packet.MarshalCursor += 2;
        if (packet.MarshalCursor >= packet.MarshalLimit) return PACKET_ENCODE_OVERFLOW;
        const unsigned short length = (unsigned short)std::wcslen(value);
        std::memcpy(destination, &length, sizeof(length));
        const unsigned int byteCount = (unsigned int)length * 2;
        packet.MarshalCursor += byteCount;
        destination += 2;
        if (packet.MarshalCursor >= packet.MarshalLimit) return PACKET_ENCODE_OVERFLOW;
        std::memcpy(destination, value, byteCount);
        packet.SetMarshalBuffer(destination + byteCount);
        return 0;
    }

    unsigned int RPCDecodeWideString(CDAPacket& packet, wchar_t** value) {
        unsigned char* source = packet.MarshalBuffer();
        packet.MarshalCursor += 2;
        if (packet.MarshalCursor >= packet.MarshalLimit) return PACKET_DECODE_OVERRUN;
        unsigned short length;
        std::memcpy(&length, source, sizeof(length));
        source += 2;
        const unsigned int byteCount = (unsigned int)length * 2;
        packet.MarshalCursor += byteCount;
        if (packet.MarshalCursor >= packet.MarshalLimit) return PACKET_DECODE_OVERRUN;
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
    if (RPCEncodeWideString(*this, Name) != 0) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&FactionID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&BaseID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&PackageID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&PilotID, 4)) return PACKET_ENCODE_OVERFLOW;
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
        std::wcsncpy(Name, decodedName, 24);
        Name[23] = L'\0';
        ::operator delete(decodedName);
    }
    if (!stream.Get(&FactionID, 4)) return MarshalError;
    if (!stream.Get(&BaseID, 4)) return MarshalError;
    if (!stream.Get(&PackageID, 4)) return MarshalError;
    if (!stream.Get(&PilotID, 4)) return MarshalError;
    return stream.Finish(outLength, false);
}

void CCharacterIDPacketBase::Dump(std::ostream& out) const {
    out << "   Character: " << CharID.Buffer << "\n";
}

void CCreateNewCharacterPacket::Dump(std::ostream& out) const {
    // Retail (both DLLs) inserts the name's address via operator<<(const void*), not its text.
    out << "   Name: " << static_cast<const void*>(Name)
        << "   Fac: " << FactionID << "   Base: " << BaseID
        << "   Pkg: " << PackageID << "   Pilot: " << PilotID << "\n";
}

// CLIENT_LOGIN: the native constructor leaves both string buffers and the creation byte
// uninitialized.
CClientLoginPacket::CClientLoginPacket() : CDAPacket(FLPACKET_CLIENT_LOGIN) {}

unsigned int CClientLoginPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // RC06b56850 / RS06c04260.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&CreateFlag, 1)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char accountLength = (unsigned char)std::wcslen(AccountName);
    const unsigned char passwordLength = (unsigned char)std::wcslen(Password);
    if (!stream.Put(&accountLength, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&passwordLength, 1)) return PACKET_ENCODE_OVERFLOW;
    if (accountLength != 0) {
        // This mutation precedes the account-buffer capacity check in retail.
        _wcslwr(AccountName);
        if (!stream.PutBlock(AccountName, (unsigned int)accountLength * 2)) return PACKET_ENCODE_OVERFLOW;
    }
    if (passwordLength != 0) {
        if (!stream.PutBlock(Password, (unsigned int)passwordLength * 2)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CClientLoginPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // Clears the two strings and createFlag (the original also clears the alignment byte
    // after it).
    std::memset(AccountName, 0, sizeof(AccountName));
    std::memset(Password, 0, sizeof(Password));
    CreateFlag = 0;
    if (!stream.Get(&CreateFlag, 1)) return MarshalError;
    unsigned char accountLength;
    unsigned char passwordLength;
    if (!stream.Get(&accountLength, 1)) return MarshalError;
    if (!stream.Get(&passwordLength, 1)) return MarshalError;
    if (accountLength != 0) {
        if (!stream.Get(AccountName, (unsigned int)accountLength * 2)) return MarshalError;
        AccountName[accountLength] = L'\0';
    }
    if (passwordLength != 0) {
        if (!stream.Get(Password, (unsigned int)passwordLength * 2)) return MarshalError;
        Password[passwordLength] = L'\0';
    }
    return stream.Finish(outLength, false);
}

void CClientLoginPacket::Dump(std::ostream& out) const {
    out << "   Account: " << static_cast<const void*>(AccountName) << "\n";
}
