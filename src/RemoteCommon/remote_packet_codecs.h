// The native wire codec shared by RemoteClient.dll and remoteserver.dll: the packet classes of the
// COMMON channel and the stream helpers (RPCWire*) that read and write them.
//
// Only scalar wire fields are copied; STL object representations never enter the stream. The
// packet classes keep each retail sender's ownership contract, with native C++ containers instead
// of VC6 layouts.
//
// Retail: RemoteClient.dll and remoteserver.dll.

#pragma once

#include "../include/rpc_packet.h"
#include "remote_equipment_codecs.h" // One shared owning equipment handle and packet base.
#include "../include/common_archetype.h" // Canonical CollisionGroupDesc.
#include "../include/common_ini.h" // Vector; packet fields use native C++ containers.
#include "../include/common_physys.h" // Quaternion; shared Common math type.
#include "../include/server_types.h" // CHARACTER_ID has one canonical declaration.
#include <cstring>
#include <intrin.h> // __movsd/__movsb: native REP MOVS encode block copies.
#include <new>
#include <list>
#include <vector>

struct FmtStr;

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
        stats.decodedBytes += length + 2u;
        // Preserve retail's comparison: payload length is compared with maximum+2.
        if (length > stats.decodedMaximum + 2u) stats.decodedMaximum = length + 2u;
        stats.decodedAverage = stats.decodedBytes / stats.decodedCount;
    }
}

class CRPCWireStream {
public:
    CRPCWireStream(CDAPacket& inPacket, void* buffer, unsigned int capacity)
        : m_Packet(inPacket) {
        m_Packet.m_MarshalCursor = 0;
        m_Packet.m_MarshalLimit = capacity;
        m_Packet.SetMarshalBuffer(static_cast<unsigned char*>(buffer));
        m_Packet.m_MarshalError = 0;
    }

    // Encode entry, identical in every native Encode body (e.g. RC06b55430..06b5544e, RS06c03650..,
    // base RC06b4e7b0..06b4e7c8): m_MarshalLimit is stored BEFORE *bufferHolder is read, then
    // m_MarshalPtr, m_MarshalCursor=0 and m_MarshalError=0. Decode keeps the constructor above.
    CRPCWireStream(CDAPacket& inPacket, unsigned char** bufferHolder, unsigned int capacity)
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
        const unsigned short header = static_cast<unsigned short>(
            (m_Packet.m_PacketID & 0xfffu) | (((m_Packet.m_PacketID >> 16) & 0xffu) << 8));
        const unsigned int destination = m_Packet.m_MarshalPtr;
        std::memcpy(reinterpret_cast<void*>(destination), &header, 2u);
        m_Packet.m_MarshalCursor = 2u;
        m_Packet.m_MarshalPtr = destination + 2u;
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
            static_cast<const unsigned char*>(value) + dwordBytes, width & 3u);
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

    // SETHULLSTATUS uses FLD/FSTP on encode (06b62d62/65,06bf8f42/45),
    // whereas its decoder uses integer MOV. Keep x87 signaling-NaN quieting and
    // exception behavior as well as ordinary float32 bytes.
    bool PutFloat(const float& value) {
        if (!Advance(4u, PACKET_ENCODE_OVERFLOW)) return false;
        const float* source = &value;
        const unsigned int cached = m_Packet.m_MarshalPtr;
        float* destination = reinterpret_cast<float*>(cached);
        __asm {
            mov eax, source
            mov edx, destination
            fld dword ptr [eax]
            fstp dword ptr [edx]
        }
        m_Packet.m_MarshalPtr = cached + 4u;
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
const unsigned int RPC_HARDPOINT_MAX_SIZE = 0x100u;

// The caller has already initialized stream for packet. These helpers never
// reset marshal state; error handling and ownership remain with each caller.
unsigned int RPCWireDecodeOwnedBlock(CDAPacket& packet, CRPCWireStream& stream,
    unsigned int& blockSize, unsigned char*& data);
unsigned int RPCGetFlattenedFmtStrSize(const FmtStr& text);
// True when FmtStr::unflatten reads only inside size bytes at data (FmtStrFlatSize); a null
// data is true (unflatten reads nothing then).
bool RPCFlatFmtStrFits(const unsigned char* data, unsigned int size);
unsigned int RPCWireEncodeCollisionGroups(CRPCWireStream& stream,
    const std::list<CollisionGroupDesc>& groups);
unsigned int RPCWireDecodeCollisionGroups(CDAPacket& packet, CRPCWireStream& stream,
    std::list<CollisionGroupDesc>& groups);

template<typename T>
inline unsigned int RPCWireEncodeScalar(CDAPacket& packet, const T& value,
    unsigned char** bufferHolder, unsigned int capacity, unsigned int* outLength) {
    // RC06b55430 / RS06c03650 (CLIENT04 and the other integer scalars): a failed
    // reservation returns literal 0x16 without rewriting the sticky m_MarshalError.
    CRPCWireStream stream(packet, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&value, sizeof(T))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

template<>
inline unsigned int RPCWireEncodeScalar<float>(CDAPacket& packet, const float& value,
    unsigned char** bufferHolder, unsigned int capacity, unsigned int* outLength) {
    // RC06b5aa00 / RS06c07a90 (REQHULLSTATUS): FLD/FSTP into the cached destination.
    CRPCWireStream stream(packet, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.PutFloat(value)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

template<typename T>
inline unsigned int RPCWireDecodeScalar(CDAPacket& packet, T& value,
    const unsigned char* buffer, unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(packet, const_cast<unsigned char*>(buffer), size);
    stream.Get(&value, sizeof(T));
    return stream.Finish(outLength, false);
}

template<typename T>
inline int RPCWirePacketFactory(CDAPacket** outPacket) {
    *outPacket = nullptr;
    T* packet = new (std::nothrow) T;
    if (packet == nullptr) return PACKET_FACTORY_NO_MEMORY;
    *outPacket = packet;
    return PACKET_FACTORY_OK;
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
        return RPCWirePacketFactory<CScalarPacket>(outPacket);
    }
    T m_Value;
};

class CConnectResponsePacket : public CScalarPacket<FLPACKET_SERVER_CONNECTRESPONSE, unsigned int> {
public:
    void Dump(std::ostream& out) const override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CConnectResponsePacket>(outPacket);
    }
};
class CLoginResponsePacket : public CScalarPacket<FLPACKET_SERVER_LOGINRESPONSE, unsigned char> {
public:
    void Dump(std::ostream& out) const override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CLoginResponsePacket>(outPacket);
    }
};
using CSetShipArchPacket = CScalarPacket<FLPACKET_SERVER_SETSHIPARCH, unsigned int>;
using CSetHullStatusPacket = CScalarPacket<FLPACKET_SERVER_SETHULLSTATUS, float>;
using CRequestChangeCashPacket = CScalarPacket<FLPACKET_CLIENT_REQCHANGECASH, int, false>;
using CRequestSetCashPacket = CScalarPacket<FLPACKET_CLIENT_REQSETCASH, int, false>;

class CSaveGamePacket : public CDAPacket {
public:
    CSaveGamePacket();
    ~CSaveGamePacket() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void CopyDescription(const wchar_t* source, unsigned int count);
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CSaveGamePacket>(outPacket);
    }
    CHARACTER_ID m_CharacterID;
    // Zero from the constructor (retail leaves both uninitialised).
    wchar_t* m_Description;
    unsigned int m_DescriptionCount;
};

class CTradeResponsePacket : public CDAPacket {
public:
    CTradeResponsePacket();
    ~CTradeResponsePacket() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void CopyData(const unsigned char* source, unsigned int size);
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CTradeResponsePacket>(outPacket);
    }
    unsigned int m_DataSize;
    unsigned char* m_Data;
};

class CMissionResponsePacket : public CDAPacket {
public:
    CMissionResponsePacket() : CDAPacket(FLPACKET_CLIENT_MISSIONRESPONSE) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CMissionResponsePacket>(outPacket);
    }
    // TODO: recover the semantic name of the first native DWORD argument.
    unsigned int m_OfferID;
    unsigned long m_OfferKind;
    unsigned char m_Accepted;
};

using CGFSelectObjectPacket = CScalarPacket<FLPACKET_CLIENT_GFSELECTOBJECT, unsigned int, false>;
using CAbortMissionPacket = CScalarPacket<FLPACKET_CLIENT_ABORT_MISSION, unsigned int, false>;
using CRTCDonePacket = CScalarPacket<FLPACKET_CLIENT_RTCDONE, unsigned int>;
using CMissionSaveBPacket = CScalarPacket<FLPACKET_CLIENT_MISSIONSAVEB, unsigned int, false>;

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
        return RPCWirePacketFactory<CDwordPairPacket>(outPacket);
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
        return RPCWirePacketFactory<CDwordTriplePacket>(outPacket);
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
        return RPCWirePacketFactory<CDwordQuadPacket>(outPacket);
    }
    // TODO: recover semantic names of the native record fields.
    unsigned int Field_0x00;
    unsigned int Field_0x04;
    unsigned int Field_0x08;
    unsigned int Field_0x0c;
};

using CLaunchCompletePacket = CDwordPairPacket<FLPACKET_CLIENT_LAUNCHCOMPLETE>;
using CJumpInCompletePacket = CDwordPairPacket<FLPACKET_CLIENT_JUMPINCOMPLETE, true>;
using CGFGoodSellPacket = CDwordTriplePacket<FLPACKET_CLIENT_GFGOODSELL>;
using CHailPacket = CDwordTriplePacket<FLPACKET_CLIENT_HAIL, true>;
using CGFGoodBuyPacket = CDwordQuadPacket<FLPACKET_CLIENT_GFGOODBUY>;
using CCommCompletePacket = CDwordQuadPacket<FLPACKET_CLIENT_COMMCOMPLETE>;

using CDockPacket = CScalarPacket<FLPACKET_CLIENT_DOCK, unsigned int, false>;
using CCargoScanPacket = CDwordPairPacket<FLPACKET_CLIENT_CARGOSCAN>;
using CGFGoodVaporizedPacket = CDwordTriplePacket<FLPACKET_CLIENT_GFGOODVAPORIZED>;

class CMunitionCollisionPacket : public CDAPacket {
public:
    CMunitionCollisionPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CMunitionCollisionPacket>(outPacket);
    }
    // TODO: semantic names of the neutral native fields are not yet proven.
    unsigned int m_ProjectileArchID;
    unsigned int m_AttackerID;
    unsigned int m_ObjectID;
    unsigned short m_SubObjID;
    Vector m_HitPosition;
};

class CObjectCollisionPacket : public CDAPacket {
public:
    CObjectCollisionPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CObjectCollisionPacket>(outPacket);
    }
    // TODO: semantic names of the neutral native fields are not yet proven.
    unsigned int m_TargetObjectID;
    unsigned short m_TargetSubObjID;
    unsigned int m_ObjectID;
    unsigned short m_SubObjID;
    float m_Damage;
};

class CBadlandsObjectCollisionPacket : public CDAPacket {
public:
    CBadlandsObjectCollisionPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CBadlandsObjectCollisionPacket>(outPacket);
    }
    // TODO: semantic names of the neutral native fields are not yet proven.
    unsigned int m_BadLandsObjID;
    unsigned short m_SubObjID;
    unsigned int m_ObjectID;
};

class CMineAsteroidPacket : public CDAPacket {
public:
    CMineAsteroidPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CMineAsteroidPacket>(outPacket);
    }
    unsigned int m_SystemID;
    Vector m_Position;
    unsigned int m_LootID;
    unsigned int m_SecondaryLoot;
    unsigned int m_Quantity;
};

class CSetManeuverPacket : public CDAPacket {
public:
    CSetManeuverPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CSetManeuverPacket>(outPacket);
    }
    // TODO: semantic names of the neutral native fields are not yet proven.
    unsigned int m_ShipFrom;
    unsigned int m_ObjectID;
    unsigned int m_Flag;
};

class CRequestEventPacket : public CDAPacket {
public:
    CRequestEventPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CRequestEventPacket>(outPacket);
    }
    // TODO: semantic names of the neutral native fields are not yet proven.
    unsigned char m_EventType;
    unsigned int m_ShipID;
    unsigned int m_TargetID;
    unsigned int m_SecondID;
    unsigned char m_Flag;
};

class CRequestCancelPacket : public CDAPacket {
public:
    CRequestCancelPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CRequestCancelPacket>(outPacket);
    }
    // TODO: semantic names of the neutral native fields are not yet proven.
    unsigned char m_EventType;
    unsigned int m_ShipID;
    unsigned int m_TargetID;
    unsigned char Field_0x0c; // +0x0c  <- IServer::RequestCancel Arg3 (byte); lands in DockCancel msg[2], which Content
                              // never reads
};


class CRequestEquipmentPacket : public CServerEquipListPacketBase {
public:
    CRequestEquipmentPacket() : CServerEquipListPacketBase(FLPACKET_CLIENT_REQEQUIPMENT) {}
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CRequestEquipmentPacket>(outPacket);
    }
};

class CRequestCargoPacket : public CServerEquipListPacketBase {
public:
    CRequestCargoPacket() : CServerEquipListPacketBase(FLPACKET_CLIENT_REQCARGO) {}
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CRequestCargoPacket>(outPacket);
    }
};

class CRequestCollisionGroupsPacket : public CDAPacket {
public:
    CRequestCollisionGroupsPacket() : CDAPacket(FLPACKET_CLIENT_REQCOLLISIONGROUPS) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CRequestCollisionGroupsPacket>(outPacket);
    }
    // Modern allocation and value-initialized partial nodes differ from retail's
    // uninitialized two-DWORD node copy, including Pad02; retain this explicit gap.
    std::list<CollisionGroupDesc> m_Groups;
};

using CRequestShipArchPacket = CScalarPacket<FLPACKET_CLIENT_REQSHIPARCH, unsigned int, false>;
using CRequestHullStatusPacket = CScalarPacket<FLPACKET_CLIENT_REQHULLSTATUS, float>;
using CInterfaceItemUsedPacket = CScalarPacket<FLPACKET_CLIENT_INTERFACEITEMUSED, unsigned int, false>;
class CRequestDifficultyScalePacket : public CScalarPacket<FLPACKET_CLIENT_REQDIFFICULTYSCALE, float, false> {
public:
    CRequestDifficultyScalePacket() { m_Value = 1.0f; }
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CRequestDifficultyScalePacket>(outPacket);
    }
};

class CRequestRemoveItemPacket : public CDAPacket {
public:
    CRequestRemoveItemPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CRequestRemoveItemPacket>(outPacket);
    }
    unsigned int m_EquipID;
    int m_Count;
};

class CRequestUseItemPacket : public CDAPacket {
public:
    CRequestUseItemPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CRequestUseItemPacket>(outPacket);
    }
    unsigned int m_ObjectID;
    unsigned short m_ItemID;
    unsigned short m_Count;
};

class CRequestInvincibilityPacket : public CDAPacket {
public:
    CRequestInvincibilityPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CRequestInvincibilityPacket>(outPacket);
    }
    unsigned int m_ShipID;
    unsigned char m_Reason;
    unsigned char m_Invincible;
};

// Own the exact byte block the native request carries, including a terminator
// only when its producer supplies one. It is not an implicit C++ string codec.
class CItemChangePacketBase : public CDAPacket {
public:
    explicit CItemChangePacketBase(unsigned int packetTypeID);
    ~CItemChangePacketBase() override;
    void CopyHardpoint(const void* data, unsigned int size);
    int m_Count;
    float m_Health;
    unsigned char m_Mounted;
    unsigned int m_HardpointSize;
    char* m_Hardpoint;
protected:
    unsigned int EncodeFields(const unsigned int& selector, unsigned char** bufferHolder,
        unsigned int capacity, unsigned int* outLength);
    unsigned int DecodeFields(unsigned int& selector, const unsigned char* buffer,
        unsigned int size, unsigned int* outLength);
};

class CRequestAddItemPacket : public CItemChangePacketBase {
public:
    CRequestAddItemPacket() : CItemChangePacketBase(FLPACKET_CLIENT_REQADDITEM), m_ArchID(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        return EncodeFields(m_ArchID, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        return DecodeFields(m_ArchID, buffer, size, outLength);
    }
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CRequestAddItemPacket>(outPacket);
    }
    unsigned int m_ArchID;
};

class CRequestModifyItemPacket : public CItemChangePacketBase {
public:
    CRequestModifyItemPacket() : CItemChangePacketBase(FLPACKET_CLIENT_REQMODIFYITEM), m_EquipID(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        return EncodeFields(m_EquipID, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        return DecodeFields(m_EquipID, buffer, size, outLength);
    }
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CRequestModifyItemPacket>(outPacket);
    }
    unsigned int m_EquipID;
};

using CEnterBasePacket = CScalarPacket<FLPACKET_CLIENT_ENTERBASE, unsigned int, false>;
using CExitBasePacket = CScalarPacket<FLPACKET_CLIENT_EXITBASE, unsigned int, false>;
using CEnterLocationPacket = CScalarPacket<FLPACKET_CLIENT_ENTERLOCATION, unsigned int, false>;
using CExitLocationPacket = CScalarPacket<FLPACKET_CLIENT_EXITLOCATION, unsigned int, false>;
using CSystemSwitchOutCompletePacket = CScalarPacket<FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE, unsigned int, false>;

class CRequestLaunchPacket : public CScalarPacket<FLPACKET_CLIENT_REQUESTLAUNCH, unsigned int, false> {
public:
    void Dump(std::ostream& out) const override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CRequestLaunchPacket>(outPacket);
    }
};

class CClientInfoRequestPacketBase : public CDAPacket {
public:
    explicit CClientInfoRequestPacketBase(unsigned int packetTypeID);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int m_ID;
    unsigned char m_Full; // Native wire byte is retained without normalization.
};
template<unsigned int packetTypeID>
class CClientInfoRequestPacket : public CClientInfoRequestPacketBase {
public:
    CClientInfoRequestPacket() : CClientInfoRequestPacketBase(packetTypeID) {}
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CClientInfoRequestPacket>(outPacket);
    }
};
using CRequestBaseInfoPacket = CClientInfoRequestPacket<FLPACKET_CLIENT_REQUESTBASEINFO>;
using CRequestLocationInfoPacket = CClientInfoRequestPacket<FLPACKET_CLIENT_REQUESTLOCATIONINFO>;

template<unsigned int id>
class CEmptyPacket : public CDAPacket {
public:
    CEmptyPacket() : CDAPacket(id) {}
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CEmptyPacket>(outPacket);
    }
};
using CRequestCharInfoPacket = CEmptyPacket<FLPACKET_CLIENT_REQUESTCHARINFO>;
using CRequestNewCharInfoPacket = CEmptyPacket<FLPACKET_CLIENT_REQUESTNEWCHARINFO>;
using CSkipAutosavePacket = CEmptyPacket<FLPACKET_CLIENT_SKIP_AUTOSAVE>;
using CRequestCreateShipPacket = CEmptyPacket<FLPACKET_CLIENT_REQUESTCREATESHIP>;
using CGFRequestShipInfoPacket = CEmptyPacket<FLPACKET_CLIENT_GFREQUESTSHIPINFO>;

class CDebugCreateShipPacket : public CDAPacket {
public:
    CDebugCreateShipPacket();
    ~CDebugCreateShipPacket() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CDebugCreateShipPacket>(outPacket);
    }

    // TODO: establish the meaning of these native fields. Offsets describe the
    // retail payload; this modern owning representation is never copied to wire.
    unsigned int Field_0x00;
    unsigned int Field_0x04;
    unsigned int Field_0x08;
    unsigned int Field_0x0c;
    unsigned int Field_0x10;
    Vector Field_0x14;
    Vector Field_0x20;
    Quaternion m_Orientation;
    unsigned int Field_0x3c;
    wchar_t* m_WideData;
    unsigned int m_WideCount;
    unsigned char* m_DataA;
    unsigned int m_DataSizeA;
    unsigned char* m_DataB;
    unsigned int m_DataSizeB;
    unsigned int Field_0x50;
    unsigned int Field_0x54;
    unsigned int Field_0x58;
    unsigned int Field_0x5c;
    unsigned int m_ArrayCount;
    unsigned int* m_ArrayData;
};

class CDebugLoadSystemPacket : public CDAPacket {
public:
    CDebugLoadSystemPacket();
    ~CDebugLoadSystemPacket() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CDebugLoadSystemPacket>(outPacket);
    }
    char* m_Data;
    unsigned int m_DataSize;
};

class CDebugDestroyObjectPacket : public CDAPacket {
public:
    CDebugDestroyObjectPacket() : CDAPacket(FLPACKET_CLIENT_DBGDESTROYOBJECT) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CDebugDestroyObjectPacket>(outPacket);
    }
    unsigned int Field_0x00; // codec-only: DBGDESTROYOBJECT has no sender in release and its receiver FDUMPs
    unsigned short Field_0x04; // codec-only: DBGDESTROYOBJECT has no sender in release and its receiver FDUMPs
};

class CDebugConsolePacket : public CDAPacket {
public:
    CDebugConsolePacket() : CDAPacket(FLPACKET_CLIENT_DBGCONSOLE), Field_0x00(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CDebugConsolePacket>(outPacket);
    }
    unsigned int Field_0x00; // codec-only: DBGCONSOLE has no sender in release and its receiver FDUMPs
    unsigned char m_Command[128];
};

class CDebugRelocateShipPacket : public CDAPacket {
public:
    CDebugRelocateShipPacket()
        : CDAPacket(FLPACKET_CLIENT_DBGRELOCATE_SHIP), m_Position{0.0f, 0.0f, 0.0f} {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CDebugRelocateShipPacket>(outPacket);
    }
    unsigned int Field_0x00; // codec-only: DBGRELOCATE_SHIP has no sender in release and its receiver FDUMPs
    Vector m_Position;
};

class CDebugFreeSystemPacket : public CDAPacket {
public:
    CDebugFreeSystemPacket() : CDAPacket(FLPACKET_CLIENT_DBGFREESYSTEM) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CDebugFreeSystemPacket>(outPacket);
    }
};

class CCharacterIDPacketBase : public CDAPacket {
public:
    explicit CCharacterIDPacketBase(unsigned int id);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    CHARACTER_ID m_CharacterID;
};
template<unsigned int id>
class CCharacterIDPacket : public CCharacterIDPacketBase {
public:
    CCharacterIDPacket() : CCharacterIDPacketBase(id) {}
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CCharacterIDPacket>(outPacket);
    }
};
using CSelectCharacterPacket = CCharacterIDPacket<FLPACKET_CLIENT_SELECTCHARACTER>;
using CDestroyCharacterPacket = CCharacterIDPacket<FLPACKET_CLIENT_DESTROYCHAR>;

class CCreateNewCharacterPacket : public CDAPacket {
public:
    CCreateNewCharacterPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CCreateNewCharacterPacket>(outPacket);
    }
    // Retail RC uses 24 wchar_t, RS 64 (the sender's buffer). The decoder copies at most
    // RC's 24; these fields express values, never offsets in a VC6 object representation.
    wchar_t m_Name[64];
    unsigned int m_FactionID;
    unsigned int m_BaseID;
    unsigned int m_PackageID;
    unsigned int m_PilotID;
};

// These eight retail classes share the byte-buffer wire body, but their senders
// have different ownership contracts. The pointer remains a pointer, never an STL
// object representation in the packet stream. The destructor is its RAII owner.
class CCommonBufferPacketBase : public CDAPacket {
public:
    CCommonBufferPacketBase(unsigned int id, bool inNullTerminate);
    ~CCommonBufferPacketBase() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;

    // The two copy forms preserve the different native RC/RS ownership order.
    void BorrowData(unsigned char* inData, unsigned int size);
    void AdoptData(unsigned char* inData, unsigned int size);
    void CopyData(const void* inData, unsigned int size);
    void CopyDataIfNull(const void* inData, unsigned int size);

    unsigned char* m_Data;
    unsigned int m_DataSize; // Native constructor deliberately leaves this unset.
    bool m_OwnsData;
private:
    const bool m_NullTerminate;
};

template<unsigned int id, bool terminatePayloadData = false>
class CCommonBufferPacket : public CCommonBufferPacketBase {
public:
    CCommonBufferPacket() : CCommonBufferPacketBase(id, terminatePayloadData) {}
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CCommonBufferPacket>(outPacket);
    }
};

using CSetWeaponGroupPacket = CCommonBufferPacket<FLPACKET_COMMON_SET_WEAPON_GROUP, true>;
using CSetVisitedStatePacket = CCommonBufferPacket<FLPACKET_COMMON_SET_VISITED_STATE>;
using CRequestBestPathPacket = CCommonBufferPacket<FLPACKET_COMMON_REQUEST_BEST_PATH>;
using CRequestPlayerStatsPacket = CCommonBufferPacket<FLPACKET_COMMON_REQUEST_PLAYER_STATS>;
using CRequestGroupPositionsPacket = CCommonBufferPacket<FLPACKET_COMMON_REQUEST_GROUP_POSITIONS>;
using CSetMissionLogPacket = CCommonBufferPacket<FLPACKET_COMMON_SET_MISSION_LOG>;
using CSetInterfaceStatePacket = CCommonBufferPacket<FLPACKET_COMMON_SET_INTERFACE_STATE>;
using CRequestRankLevelPacket = CCommonBufferPacket<FLPACKET_COMMON_REQUEST_RANK_LEVEL>;

class CUpdateObjectPacket : public CDAPacket {
public:
    CUpdateObjectPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CUpdateObjectPacket>(outPacket);
    }
    unsigned char m_State; // TODO: object-update flag semantics.
    unsigned int m_ObjectID;
    Vector m_Position;
    Quaternion m_Orientation;
    float m_UpdateTime;
    float m_Throttle; // TODO: meaning of the fifth quantized float.
};

class CPlayerTradePacket : public CDAPacket {
public:
    CPlayerTradePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CPlayerTradePacket>(outPacket);
    }
    // Fields coexist as in retail; a variant would discard untouched decode state.
    unsigned int m_Action;
    int m_Reason;
    unsigned int m_TargetPlayer;
    int m_Money;
    unsigned char m_Accepted;
    unsigned int m_EquipArchID;
    int m_EquipCount;
    float m_EquipHealth;
    unsigned short m_EquipID;
};

class CChatMsgPacket : public CDAPacket {
public:
    CChatMsgPacket();
    ~CChatMsgPacket() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CChatMsgPacket>(outPacket);
    }
    unsigned int m_TargetID;
    unsigned int m_SenderID; // TODO: meaning of the second chat DWORD.
    unsigned int m_DataSize;
    unsigned char* m_Data;
};

class CPopUpDialogPacket : public CDAPacket {
public:
    CPopUpDialogPacket();
    ~CPopUpDialogPacket() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CPopUpDialogPacket>(outPacket);
    }
    unsigned int m_TitleSize;
    unsigned char* m_TitleData;
    unsigned int m_TextSize;
    unsigned char* m_TextData;
    unsigned int m_Buttons; // TODO: semantics of the final dialog DWORD.
};

class CClientLoginPacket : public CDAPacket {
public:
    CClientLoginPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CClientLoginPacket>(outPacket);
    }
    wchar_t m_AccountName[256];
    wchar_t m_Password[256]; // TODO: semantic identity of the second login string.
    unsigned char m_CreateFlag;
    unsigned char m_Padding[3];
};

class CFireWeaponPacket : public CDAPacket {
public:
    CFireWeaponPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int m_ObjectID;
    Vector m_TargetPos;
    std::vector<unsigned short> m_Hardpoints;
};

class CTractorObjectsPacket : public CDAPacket {
public:
    CTractorObjectsPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int m_ObjectID;
    unsigned short m_TractorEquipID;
    std::vector<unsigned int> m_TargetIDs;
};

class CGoTradeLanePacket : public CDAPacket {
public:
    CGoTradeLanePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int m_ObjectID;
    unsigned int m_TradelaneRing1;
    unsigned int m_TradelaneRing2;
    unsigned char m_MidLane; // TODO: semantics of the fourth value, passed as a bool.
};

class CJettisonCargoPacket : public CDAPacket {
public:
    CJettisonCargoPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int m_ObjectID;
    unsigned short m_ItemID;
    unsigned int m_Count;
};

class CActivateEquipPacket : public CDAPacket {
public:
    CActivateEquipPacket() : CDAPacket(FLPACKET_COMMON_ACTIVATEEQUIP), m_EquipID(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        // RC06b67c60 / RS06bfef50: every failed reservation returns literal 0x16.
        CRPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_EquipID, 2u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_Active, 1u)) return PACKET_ENCODE_OVERFLOW;
        return stream.FinishEncodeSuccess(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
        if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
        if (!stream.Get(&m_EquipID, 2u)) return m_MarshalError;
        if (!stream.Get(&m_Active, 1u)) return m_MarshalError;
        return stream.Finish(outLength, false);
    }
    unsigned int m_ObjectID;
    unsigned char m_Active;
    unsigned char m_Padding;
    unsigned short m_EquipID;
};

class CActivateCruisePacket : public CDAPacket {
public:
    CActivateCruisePacket() : CDAPacket(FLPACKET_COMMON_ACTIVATECRUISE) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        // RC06b67f10 / RS06bff200: every failed reservation returns literal 0x16.
        CRPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_Active, 1u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_DisruptCruise, 1u)) return PACKET_ENCODE_OVERFLOW;
        return stream.FinishEncodeSuccess(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
        if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
        if (!stream.Get(&m_Active, 1u)) return m_MarshalError;
        if (!stream.Get(&m_DisruptCruise, 1u)) return m_MarshalError;
        return stream.Finish(outLength, false);
    }
    unsigned int m_ObjectID;
    unsigned char m_Active;
    unsigned char m_DisruptCruise; // TODO: second cruise flag semantics beyond bool normalization.
};

class CActivateThrustersPacket : public CDAPacket {
public:
    CActivateThrustersPacket() : CDAPacket(FLPACKET_COMMON_ACTIVATETHRUSTERS) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        // RC06b686f0 / RS06bff9e0: every failed reservation returns literal 0x16.
        CRPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_Active, 1u)) return PACKET_ENCODE_OVERFLOW;
        return stream.FinishEncodeSuccess(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
        if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
        if (!stream.Get(&m_Active, 1u)) return m_MarshalError;
        return stream.Finish(outLength, false);
    }
    unsigned int m_ObjectID;
    unsigned char m_Active;
};

class CSetTargetPacket : public CDAPacket {
public:
    CSetTargetPacket() : CDAPacket(FLPACKET_COMMON_SETTARGET), m_SubObjID(0), m_TargetSubObjID(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        // RC06b68980 / RS06bffc70: every failure returns EBP=0x16 (06b689d7).
        CRPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_TargetID, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_SubObjID, 2u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_TargetSubObjID, 2u)) return PACKET_ENCODE_OVERFLOW;
        return stream.FinishEncodeSuccess(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
        if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
        if (!stream.Get(&m_TargetID, 4u)) return m_MarshalError;
        if (!stream.Get(&m_SubObjID, 2u)) return m_MarshalError;
        if (!stream.Get(&m_TargetSubObjID, 2u)) return m_MarshalError;
        return stream.Finish(outLength, false);
    }
    unsigned int m_ObjectID;
    unsigned int m_TargetID;
    unsigned short m_SubObjID;
    unsigned short m_TargetSubObjID;
};

class CStopTradeLanePacket : public CDAPacket {
public:
    CStopTradeLanePacket() : CDAPacket(FLPACKET_COMMON_STOPTRADELANE), m_ShipID(0), m_TradeLaneRing1(0), m_TradeLaneRing2(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        // RC06b68440 / RS06bff730: every failed reservation returns literal 0x16.
        CRPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        if (!stream.Put(&m_ShipID, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_TradeLaneRing1, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_TradeLaneRing2, 4u)) return PACKET_ENCODE_OVERFLOW;
        return stream.FinishEncodeSuccess(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
        if (!stream.Get(&m_ShipID, 4u)) return m_MarshalError;
        if (!stream.Get(&m_TradeLaneRing1, 4u)) return m_MarshalError;
        if (!stream.Get(&m_TradeLaneRing2, 4u)) return m_MarshalError;
        return stream.Finish(outLength, false);
    }
    unsigned int m_ShipID;
    unsigned int m_TradeLaneRing1;
    unsigned int m_TradeLaneRing2;
};

// All 21 native COMMON packet types use concrete classes shared by both DLLs.
// The registrator's native null/return contract is recovered separately.
inline int RPCRegisterCommonPackets(CPacketFactory* packetFactory) {
    if (packetFactory == nullptr) return 4;
    packetFactory->RegisterType(FLPACKET_COMMON_FIREWEAPON, "FLPACKET_COMMON_FIREWEAPON",
        &RPCWirePacketFactory<CFireWeaponPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_UPDATEOBJECT, "FLPACKET_COMMON_UPDATEOBJECT",
        &CUpdateObjectPacket::Factory);
    packetFactory->RegisterType(FLPACKET_COMMON_CHATMSG, "FLPACKET_COMMON_CHATMSG",
        &CChatMsgPacket::Factory);
    packetFactory->RegisterType(FLPACKET_COMMON_ACTIVATEEQUIP, "FLPACKET_COMMON_ACTIVATEEQUIP",
        &RPCWirePacketFactory<CActivateEquipPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_SETTARGET, "FLPACKET_COMMON_SETTARGET",
        &RPCWirePacketFactory<CSetTargetPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_ACTIVATECRUISE, "FLPACKET_COMMON_ACTIVATECRUISE",
        &RPCWirePacketFactory<CActivateCruisePacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_ACTIVATETHRUSTERS, "FLPACKET_COMMON_ACTIVATETHRUSTERS",
        &RPCWirePacketFactory<CActivateThrustersPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_GOTRADELANE, "FLPACKET_COMMON_GOTRADELANE",
        &RPCWirePacketFactory<CGoTradeLanePacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_STOPTRADELANE, "FLPACKET_COMMON_STOPTRADELANE",
        &RPCWirePacketFactory<CStopTradeLanePacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_SET_WEAPON_GROUP, "FLPACKET_COMMON_SET_WEAPON_GROUP",
        &CSetWeaponGroupPacket::Factory);
    packetFactory->RegisterType(FLPACKET_COMMON_PLAYER_TRADE, "FLPACKET_COMMON_PLAYER_TRADE",
        &CPlayerTradePacket::Factory);
    packetFactory->RegisterType(FLPACKET_COMMON_SET_VISITED_STATE, "FLPACKET_COMMON_SET_VISITED_STATE",
        &CSetVisitedStatePacket::Factory);
    packetFactory->RegisterType(FLPACKET_COMMON_JETTISONCARGO, "FLPACKET_COMMON_JETTISONCARGO",
        &RPCWirePacketFactory<CJettisonCargoPacket>);
    packetFactory->RegisterType(FLPACKET_COMMON_REQUEST_BEST_PATH, "FLPACKET_COMMON_REQUEST_BEST_PATH",
        &CRequestBestPathPacket::Factory);
    packetFactory->RegisterType(FLPACKET_COMMON_REQUEST_PLAYER_STATS, "FLPACKET_COMMON_REQUEST_PLAYER_STATS",
        &CRequestPlayerStatsPacket::Factory);
    packetFactory->RegisterType(FLPACKET_COMMON_POP_UP_DIALOG, "FLPACKET_COMMON_POP_UP_DIALOG",
        &CPopUpDialogPacket::Factory);
    packetFactory->RegisterType(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS, "FLPACKET_COMMON_REQUEST_GROUP_POSITIONS",
        &CRequestGroupPositionsPacket::Factory);
    packetFactory->RegisterType(FLPACKET_COMMON_SET_MISSION_LOG, "FLPACKET_COMMON_SET_MISSION_LOG",
        &CSetMissionLogPacket::Factory);
    packetFactory->RegisterType(FLPACKET_COMMON_REQUEST_RANK_LEVEL, "FLPACKET_COMMON_REQUEST_RANK_LEVEL",
        &CRequestRankLevelPacket::Factory);
    packetFactory->RegisterType(FLPACKET_COMMON_SET_INTERFACE_STATE, "FLPACKET_COMMON_SET_INTERFACE_STATE",
        &CSetInterfaceStatePacket::Factory);
    packetFactory->RegisterType(FLPACKET_COMMON_TRACTOROBJECTS, "FLPACKET_COMMON_TRACTOROBJECTS",
        &RPCWirePacketFactory<CTractorObjectsPacket>);
    return 0;
}

inline int RPCRegisterClientPackets(CPacketFactory* packetFactory) {
    if (packetFactory == nullptr) return 4;
    packetFactory->RegisterType(FLPACKET_CLIENT_REQCHANGECASH, "FLPACKET_CLIENT_REQCHANGECASH",
        &CRequestChangeCashPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQSETCASH, "FLPACKET_CLIENT_REQSETCASH",
        &CRequestSetCashPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQREMOVEITEM, "FLPACKET_CLIENT_REQREMOVEITEM",
        &CRequestRemoveItemPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQMODIFYITEM, "FLPACKET_CLIENT_REQMODIFYITEM",
        &CRequestModifyItemPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQCARGO, "FLPACKET_CLIENT_REQCARGO",
        &CRequestCargoPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQADDITEM, "FLPACKET_CLIENT_REQADDITEM",
        &CRequestAddItemPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQSHIPARCH, "FLPACKET_CLIENT_REQSHIPARCH",
        &CRequestShipArchPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQEQUIPMENT, "FLPACKET_CLIENT_REQEQUIPMENT",
        &CRequestEquipmentPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_MUNCOLLISION, "FLPACKET_CLIENT_MUNCOLLISION",
        &CMunitionCollisionPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_BADLANDSOBJCOLLISION, "FLPACKET_CLIENT_BADLANDSOBJCOLLISION",
        &CBadlandsObjectCollisionPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_OBJCOLLISION, "FLPACKET_CLIENT_OBJCOLLISION",
        &CObjectCollisionPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUEST_EVENT, "FLPACKET_CLIENT_REQUEST_EVENT",
        &CRequestEventPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUEST_CANCEL, "FLPACKET_CLIENT_REQUEST_CANCEL",
        &CRequestCancelPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_CARGOSCAN, "FLPACKET_CLIENT_CARGOSCAN",
        &CCargoScanPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUESTLAUNCH, "FLPACKET_CLIENT_REQUESTLAUNCH",
        &CRequestLaunchPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUESTCHARINFO, "FLPACKET_CLIENT_REQUESTCHARINFO",
        &CRequestCharInfoPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_SKIP_AUTOSAVE, "FLPACKET_CLIENT_SKIP_AUTOSAVE",
        &CSkipAutosavePacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_SELECTCHARACTER, "FLPACKET_CLIENT_SELECTCHARACTER",
        &CSelectCharacterPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_COMMCOMPLETE, "FLPACKET_CLIENT_COMMCOMPLETE",
        &CCommCompletePacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUESTNEWCHARINFO, "FLPACKET_CLIENT_REQUESTNEWCHARINFO",
        &CRequestNewCharInfoPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_CREATENEWCHAR, "FLPACKET_CLIENT_CREATENEWCHAR",
        &CCreateNewCharacterPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_DESTROYCHAR, "FLPACKET_CLIENT_DESTROYCHAR",
        &CDestroyCharacterPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_LOGIN, "FLPACKET_CLIENT_LOGIN", &CClientLoginPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_ENTERBASE, "FLPACKET_CLIENT_ENTERBASE",
        &CEnterBasePacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUESTBASEINFO, "FLPACKET_CLIENT_REQUESTBASEINFO",
        &CRequestBaseInfoPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUESTLOCATIONINFO, "FLPACKET_CLIENT_REQUESTLOCATIONINFO",
        &CRequestLocationInfoPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_GFREQUESTSHIPINFO, "FLPACKET_CLIENT_GFREQUESTSHIPINFO",
        &CGFRequestShipInfoPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE, "FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE",
        &CSystemSwitchOutCompletePacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_EXITBASE, "FLPACKET_CLIENT_EXITBASE",
        &CExitBasePacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_ENTERLOCATION, "FLPACKET_CLIENT_ENTERLOCATION",
        &CEnterLocationPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_EXITLOCATION, "FLPACKET_CLIENT_EXITLOCATION",
        &CExitLocationPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUESTCREATESHIP, "FLPACKET_CLIENT_REQUESTCREATESHIP",
        &CRequestCreateShipPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_INTERFACEITEMUSED, "FLPACKET_CLIENT_INTERFACEITEMUSED",
        &CInterfaceItemUsedPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_RTCDONE, "FLPACKET_CLIENT_RTCDONE",
        &CRTCDonePacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_ABORT_MISSION, "FLPACKET_CLIENT_ABORT_MISSION",
        &CAbortMissionPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_LAUNCHCOMPLETE, "FLPACKET_CLIENT_LAUNCHCOMPLETE",
        &CLaunchCompletePacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_JUMPINCOMPLETE, "FLPACKET_CLIENT_JUMPINCOMPLETE",
        &CJumpInCompletePacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_HAIL, "FLPACKET_CLIENT_HAIL",
        &CHailPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_GFGOODBUY, "FLPACKET_CLIENT_GFGOODBUY",
        &CGFGoodBuyPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_GFGOODSELL, "FLPACKET_CLIENT_GFGOODSELL",
        &CGFGoodSellPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_GFGOODVAPORIZED, "FLPACKET_CLIENT_GFGOODVAPORIZED",
        &CGFGoodVaporizedPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_GFSELECTOBJECT, "FLPACKET_CLIENT_GFSELECTOBJECT",
        &CGFSelectObjectPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_SAVEGAME, "FLPACKET_CLIENT_SAVEGAME",
        &CSaveGamePacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_MINEASTEROID, "FLPACKET_CLIENT_MINEASTEROID",
        &CMineAsteroidPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_MISSIONRESPONSE, "FLPACKET_CLIENT_MISSIONRESPONSE",
        &CMissionResponsePacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_TRADERESPONSE, "FLPACKET_CLIENT_TRADERESPONSE",
        &CTradeResponsePacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_DBGCREATESHIP, "FLPACKET_CLIENT_DBGCREATESHIP",
        &CDebugCreateShipPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_DBGLOADSYSTEM, "FLPACKET_CLIENT_DBGLOADSYSTEM",
        &CDebugLoadSystemPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_DBGFREESYSTEM, "FLPACKET_CLIENT_DBGFREESYSTEM",
        &CDebugFreeSystemPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_DOCK, "FLPACKET_CLIENT_DOCK",
        &CDockPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_DBGCONSOLE, "FLPACKET_CLIENT_DBGCONSOLE",
        &CDebugConsolePacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_DBGDESTROYOBJECT, "FLPACKET_CLIENT_DBGDESTROYOBJECT",
        &CDebugDestroyObjectPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_DBGRELOCATE_SHIP, "FLPACKET_CLIENT_DBGRELOCATE_SHIP",
        &CDebugRelocateShipPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_SETMANEUVER, "FLPACKET_CLIENT_SETMANEUVER",
        &CSetManeuverPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQCOLLISIONGROUPS, "FLPACKET_CLIENT_REQCOLLISIONGROUPS",
        &CRequestCollisionGroupsPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQHULLSTATUS, "FLPACKET_CLIENT_REQHULLSTATUS",
        &CRequestHullStatusPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQUEST_USE_ITEM, "FLPACKET_CLIENT_REQUEST_USE_ITEM",
        &CRequestUseItemPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQINVINCIBILITY, "FLPACKET_CLIENT_REQINVINCIBILITY",
        &CRequestInvincibilityPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_MISSIONSAVEB, "FLPACKET_CLIENT_MISSIONSAVEB",
        &CMissionSaveBPacket::Factory);
    packetFactory->RegisterType(FLPACKET_CLIENT_REQDIFFICULTYSCALE, "FLPACKET_CLIENT_REQDIFFICULTYSCALE",
        &CRequestDifficultyScalePacket::Factory);
    return 0;
}
