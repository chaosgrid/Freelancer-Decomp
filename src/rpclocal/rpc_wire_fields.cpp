// Encode and Decode slots of the plain field-list packet types: seventeen slot pairs covering
// twenty-three types. Each body is a routing header, a fixed list of fixed-width fields and the
// statistics tail, and differs only in the width and order of the list.
//
// Retail: rpclocal.dll, the codec slots of the packet classes.

#include "rpc_containers.h"
#include "rpc_payloads.h"
#include "rpc_packet_classes.h"

// Seventeen Encode/Decode vtable pairs covering twenty-three packet types. Every body is
// the same skeleton -- routing header, a fixed list of fixed-width fields, the statistics
// tail -- and differs only in the width and order of that list. None allocates, calls out
// or branches beyond the per-field bounds check.
//
// Bodies are tied to types by the vtable each registry constructor stores (the XREF header
// under-reports): slot +0x04 is the encoder, +0x08 the decoder for all 162 types. Slot
// +0x00 has 51 distinct values (FUN_06d9af50, the shared scalar deleting destructor, fills
// 111); slot +0x0c has 12 (150 types share 06d8eae0, a bare `RET 0x4` dump the linker
// folded onto IServerImpl::GetServerStats; the rest are real ostream dumps, e.g.
// LAB_06dafab0 for ch3 0x06 / 0x3a).
//
// Near-identical bodies are not folded: seven 133-instruction bodies differ from
// LAB_06dae620 only in field widths, and two of them (LAB_06da67a0, LAB_06dab200) swap
// their fields on the wire relative to the payload struct.
//
// Every encoder's `if (result) return 0x16` after FUN_06da1380 is dead in retail; the port
// uses PutHeaderUnchecked with no check after it.
//
// In single player packets are queued by pointer and neither slot is called.

// ===========================================================================
// dword, word, dword -- LAB_06dae620 / LAB_06da78d0.
//   ch1 0x14 FLPACKET_COMMON_JETTISONCARGO        (PayloadCommonJettisonCargo)
//   ch3 0x3d FLPACKET_CLIENT_BADLANDSOBJCOLLISION (PayloadClientBadLandsObjCollision)
// Different fields, same layout, so one retail body serves both; marshalled through the
// ch1 struct.
// ===========================================================================
unsigned int RPCEncodeWireDwordWordDword(CDAPacket& packet, unsigned char** bufferHolder,
                                         unsigned int capacity, unsigned int* outLength) {
    const PayloadCommonJettisonCargo* wire =
        packet.PayloadAs<PayloadCommonJettisonCargo>();

    CRPCMarshalStream stream(packet, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(packet.m_PacketID));
    stream.PutDword(wire->objectID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutWord(wire->itemID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutDword(wire->count);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(packet.m_PacketID, stream.Length());
    return 0;
}

unsigned int RPCDecodeWireDwordWordDword(CDAPacket& packet, const unsigned char* buffer,
                                         unsigned int size, unsigned int* outLength) {
    PayloadCommonJettisonCargo* wire =
        packet.PayloadAs<PayloadCommonJettisonCargo>();

    CRPCMarshalStream stream(packet, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratchDword = 0;
    unsigned short scratchWord = 0;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    wire->objectID = scratchDword;
    if (!stream.GetWord(scratchWord)) {
        return stream.GetError();
    }
    wire->itemID = scratchWord;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    wire->count = scratchDword;
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(packet.m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// dword, dword, word -- LAB_06daaf90 / LAB_06dacea0.
//   ch2 0x33 FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE (PayloadServerSetMissionObjectiveState)
//   ch2 0x4a FLPACKET_SERVER_SETGUIDEDTARGET          (PayloadServerSetGuidedTarget)
// ===========================================================================
unsigned int RPCEncodeWireDwordDwordWord(CDAPacket& packet, unsigned char** bufferHolder,
                                         unsigned int capacity, unsigned int* outLength) {
    const PayloadServerSetMissionObjectiveState* wire =
        packet.PayloadAs<PayloadServerSetMissionObjectiveState>();

    CRPCMarshalStream stream(packet, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(packet.m_PacketID));
    stream.PutDword(wire->missionID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutDword(wire->objectiveIndex);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutWord(wire->state);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(packet.m_PacketID, stream.Length());
    return 0;
}

unsigned int RPCDecodeWireDwordDwordWord(CDAPacket& packet, const unsigned char* buffer,
                                         unsigned int size, unsigned int* outLength) {
    PayloadServerSetMissionObjectiveState* wire =
        packet.PayloadAs<PayloadServerSetMissionObjectiveState>();

    CRPCMarshalStream stream(packet, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratchDword = 0;
    unsigned short scratchWord = 0;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    wire->missionID = scratchDword;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    wire->objectiveIndex = scratchDword;
    if (!stream.GetWord(scratchWord)) {
        return stream.GetError();
    }
    wire->state = scratchWord;
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(packet.m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// dword, word, word -- LAB_06db19b0 / LAB_06dad690.
//   ch2 0x51 FLPACKET_SERVER_USE_ITEM         (PayloadServerUseItem)
//   ch3 0x40 FLPACKET_CLIENT_REQUEST_USE_ITEM (PayloadClientUseItem)
// ===========================================================================
unsigned int RPCEncodeWireDwordWordWord(CDAPacket& packet, unsigned char** bufferHolder,
                                        unsigned int capacity, unsigned int* outLength) {
    const PayloadServerUseItem* wire =
        packet.PayloadAs<PayloadServerUseItem>();

    CRPCMarshalStream stream(packet, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(packet.m_PacketID));
    stream.PutDword(wire->objectID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutWord(wire->equipID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutWord(wire->count);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(packet.m_PacketID, stream.Length());
    return 0;
}

unsigned int RPCDecodeWireDwordWordWord(CDAPacket& packet, const unsigned char* buffer,
                                        unsigned int size, unsigned int* outLength) {
    PayloadServerUseItem* wire =
        packet.PayloadAs<PayloadServerUseItem>();

    CRPCMarshalStream stream(packet, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratchDword = 0;
    unsigned short scratchWord = 0;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    wire->objectID = scratchDword;
    if (!stream.GetWord(scratchWord)) {
        return stream.GetError();
    }
    wire->equipID = scratchWord;
    if (!stream.GetWord(scratchWord)) {
        return stream.GetError();
    }
    wire->count = scratchWord;
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(packet.m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// dword, dword, word, word -- LAB_06da8b50 / LAB_06da8cd0.
//   ch1 0x04 FLPACKET_COMMON_SETTARGET     (PayloadCommonSetTarget)
//   ch2 0x38 FLPACKET_SERVER_ITEMTRACTORED (PayloadServerItemTractored)
// The 32-bit ids lead and the 16-bit sub-object ids follow (the reorder recorded on
// PayloadCommonSetTarget).
// ===========================================================================
unsigned int RPCEncodeWireDwordDwordWordWord(CDAPacket& packet, unsigned char** bufferHolder,
                                             unsigned int capacity, unsigned int* outLength) {
    const PayloadCommonSetTarget* wire =
        packet.PayloadAs<PayloadCommonSetTarget>();

    CRPCMarshalStream stream(packet, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(packet.m_PacketID));
    stream.PutDword(wire->objectID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutDword(wire->targetObjectID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutWord(wire->subObjID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutWord(wire->targetSubObjID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(packet.m_PacketID, stream.Length());
    return 0;
}

unsigned int RPCDecodeWireDwordDwordWordWord(CDAPacket& packet, const unsigned char* buffer,
                                             unsigned int size, unsigned int* outLength) {
    PayloadCommonSetTarget* wire =
        packet.PayloadAs<PayloadCommonSetTarget>();

    CRPCMarshalStream stream(packet, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratchDword = 0;
    unsigned short scratchWord = 0;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    wire->objectID = scratchDword;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    wire->targetObjectID = scratchDword;
    if (!stream.GetWord(scratchWord)) {
        return stream.GetError();
    }
    wire->subObjID = scratchWord;
    if (!stream.GetWord(scratchWord)) {
        return stream.GetError();
    }
    wire->targetSubObjID = scratchWord;
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(packet.m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// four flat dwords -- LAB_06daffc0 / LAB_06d9ab00.
//   ch3 0x12 FLPACKET_CLIENT_GFGOODBUY    (payload PayloadClientGFGoodBuy)
//   ch3 0x37 FLPACKET_CLIENT_COMMCOMPLETE (payload PayloadClientCommComplete)
// both read here through the shared view PayloadClientDwordQuad.
// Not the same body as RPCEncodeWireDwordBlock12 (ch2 0x31 / 0x53 / ch3 0x30, LAB_06db14f0
// / LAB_06dad820), which is three dwords behind a leading id.
// ===========================================================================
unsigned int RPCEncodeWireFourDwords(CDAPacket& packet, unsigned char** bufferHolder,
                                     unsigned int capacity, unsigned int* outLength) {
    const PayloadClientDwordQuad* wire =
        packet.PayloadAs<PayloadClientDwordQuad>();

    CRPCMarshalStream stream(packet, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(packet.m_PacketID));
    stream.PutDword(wire->Field_0x00);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutDword(wire->Field_0x04);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutDword(wire->Field_0x08);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutDword(wire->Field_0x0c);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(packet.m_PacketID, stream.Length());
    return 0;
}

unsigned int RPCDecodeWireFourDwords(CDAPacket& packet, const unsigned char* buffer,
                                     unsigned int size, unsigned int* outLength) {
    PayloadClientDwordQuad* wire =
        packet.PayloadAs<PayloadClientDwordQuad>();

    CRPCMarshalStream stream(packet, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratch = 0;
    if (!stream.GetDword(scratch)) {
        return stream.GetError();
    }
    wire->Field_0x00 = scratch;
    if (!stream.GetDword(scratch)) {
        return stream.GetError();
    }
    wire->Field_0x04 = scratch;
    if (!stream.GetDword(scratch)) {
        return stream.GetError();
    }
    wire->Field_0x08 = scratch;
    if (!stream.GetDword(scratch)) {
        return stream.GetError();
    }
    wire->Field_0x0c = scratch;
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(packet.m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// dword, byte, byte -- LAB_06db1b60 / LAB_06da6a50.
//   ch1 0x0e FLPACKET_COMMON_ACTIVATECRUISE   (PayloadCommonActivateCruise)
//   ch3 0x44 FLPACKET_CLIENT_REQINVINCIBILITY (PayloadClientInvincibility)
// The two bytes go out in payload order, +0x04 then +0x05, keeping REQINVINCIBILITY's
// reason/bool crossing intact on the wire.
// ===========================================================================
unsigned int RPCEncodeWireDwordTwoBytes(CDAPacket& packet, unsigned char** bufferHolder,
                                        unsigned int capacity, unsigned int* outLength) {
    const PayloadCommonActivateCruise* wire =
        packet.PayloadAs<PayloadCommonActivateCruise>();

    CRPCMarshalStream stream(packet, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(packet.m_PacketID));
    stream.PutDword(wire->objectID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutByte(wire->activate);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutByte(wire->disruptCruise);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(packet.m_PacketID, stream.Length());
    return 0;
}

unsigned int RPCDecodeWireDwordTwoBytes(CDAPacket& packet, const unsigned char* buffer,
                                        unsigned int size, unsigned int* outLength) {
    PayloadCommonActivateCruise* wire =
        packet.PayloadAs<PayloadCommonActivateCruise>();

    CRPCMarshalStream stream(packet, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratchDword = 0;
    unsigned char scratchByte = 0;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    wire->objectID = scratchDword;
    if (!stream.GetByte(scratchByte)) {
        return stream.GetError();
    }
    wire->activate = scratchByte;
    if (!stream.GetByte(scratchByte)) {
        return stream.GetError();
    }
    wire->disruptCruise = scratchByte;
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(packet.m_PacketID, stream.Length());
    return 0;
}

// 0x06da67a0 / 0x06da68f0 -- ch1 0x08, and the wire reorders the last two fields.
// ===========================================================================
// ch1 0x08 FLPACKET_COMMON_ACTIVATEEQUIP -- LAB_06da67a0 / LAB_06da68f0.
//
// The wire reorders: payload {objectID +0x00, activate +0x04, equipID +0x06} goes out as
// objectID, equipID, activate; the decoder reads the same order.
// ===========================================================================
unsigned int CCommonActivateEquipPacket::Encode(unsigned char** bufferHolder,
                                                           unsigned int capacity,
                                                           unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.objectID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutWord(m_Wire.equipID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutByte(m_Wire.activate);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CCommonActivateEquipPacket::Decode(const unsigned char* buffer,
                                                           unsigned int size,
                                                           unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratchDword = 0;
    unsigned short scratchWord = 0;
    unsigned char scratchByte = 0;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    m_Wire.objectID = scratchDword;
    if (!stream.GetWord(scratchWord)) {
        return stream.GetError();
    }
    m_Wire.equipID = scratchWord;
    if (!stream.GetByte(scratchByte)) {
        return stream.GetError();
    }
    m_Wire.activate = scratchByte;
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// 0x06da6b80 / 0x06da6cf0 -- ch1 0x0f, three dwords then a byte.
// ===========================================================================
// ch1 0x0f FLPACKET_COMMON_GOTRADELANE -- LAB_06da6b80 / LAB_06da6cf0.
// Three dwords then a byte, payload order throughout.
// ===========================================================================
unsigned int CCommonGoTradeLanePacket::Encode(unsigned char** bufferHolder,
                                                         unsigned int capacity,
                                                         unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.objectID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutDword(m_Wire.tradelaneRing1);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutDword(m_Wire.tradelaneRing2);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutByte(m_Wire.midLane);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CCommonGoTradeLanePacket::Decode(const unsigned char* buffer,
                                                         unsigned int size, unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratchDword = 0;
    unsigned char scratchByte = 0;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    m_Wire.objectID = scratchDword;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    m_Wire.tradelaneRing1 = scratchDword;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    m_Wire.tradelaneRing2 = scratchDword;
    if (!stream.GetByte(scratchByte)) {
        return stream.GetError();
    }
    m_Wire.midLane = scratchByte;
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// 0x06da8e30 / 0x06da8f80 -- ch2 0x0a, dword, byte, dword.
// ===========================================================================
// ch2 0x0a FLPACKET_SERVER_ACTIVATEOBJECT -- LAB_06da8e30 / LAB_06da8f80.
// dword, byte, dword -- payload order.
// ===========================================================================
unsigned int CServerActivateObjectPacket::Encode(unsigned char** bufferHolder,
                                                            unsigned int capacity,
                                                            unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.objectID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutByte(m_Wire.activate);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutDword(m_Wire.activateParam);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerActivateObjectPacket::Decode(const unsigned char* buffer,
                                                            unsigned int size,
                                                            unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratchDword = 0;
    unsigned char scratchByte = 0;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    m_Wire.objectID = scratchDword;
    if (!stream.GetByte(scratchByte)) {
        return stream.GetError();
    }
    m_Wire.activate = scratchByte;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    m_Wire.activateParam = scratchDword;
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// 0x06dab200 / 0x06dab350 -- ch2 0x47, and the wire reorders the last two fields the
// OTHER way round from ch1 0x08's.
// ===========================================================================
// ch2 0x47 FLPACKET_SERVER_CFGINTERFACENOTIFICATION -- LAB_06dab200 / LAB_06dab350.
//
// The second reordering body: payload {dword +0x00, dword +0x04, byte +0x08} goes out as
// +0x00, +0x08, +0x04 (the byte overtakes the second dword); the decoder mirrors it.
// ===========================================================================
unsigned int CServerCfgInterfaceNotificationPacket::Encode(unsigned char** bufferHolder,
                                                                      unsigned int capacity,
                                                                      unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.notifType);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutByte(m_Wire.enable);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutDword(m_Wire.param);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerCfgInterfaceNotificationPacket::Decode(const unsigned char* buffer,
                                                                      unsigned int size,
                                                                      unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratchDword = 0;
    unsigned char scratchByte = 0;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    m_Wire.notifType = scratchDword;
    if (!stream.GetByte(scratchByte)) {
        return stream.GetError();
    }
    m_Wire.enable = scratchByte;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    m_Wire.param = scratchDword;
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// 0x06daeec0 / 0x06daf010 -- ch3 0x14, dword, dword, byte.
// ===========================================================================
// ch3 0x14 FLPACKET_CLIENT_MISSIONRESPONSE -- LAB_06daeec0 / LAB_06daf010.
// dword, dword, byte -- payload order.
// ===========================================================================
unsigned int CClientMissionResponsePacket::Encode(unsigned char** bufferHolder,
                                                             unsigned int capacity,
                                                             unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.offerID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutDword(m_Wire.offerKind);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutByte(m_Wire.accepted);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CClientMissionResponsePacket::Decode(const unsigned char* buffer,
                                                             unsigned int size,
                                                             unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratchDword = 0;
    unsigned char scratchByte = 0;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    m_Wire.offerID = scratchDword;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    m_Wire.offerKind = scratchDword;
    if (!stream.GetByte(scratchByte)) {
        return stream.GetError();
    }
    m_Wire.accepted = scratchByte;
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// 0x06daa820 / 0x06daa990 -- ch2 0x44, dword then three consecutive bytes.
// ===========================================================================
// ch2 0x44 FLPACKET_SERVER_REQUEST_RETURNED -- LAB_06daa820 / LAB_06daa990.
// dword then three consecutive bytes (+0x04 / +0x05 / +0x06), raw on the wire; the
// signed/unsigned split is the receiver's.
// ===========================================================================
unsigned int CServerRequestReturnedPacket::Encode(unsigned char** bufferHolder,
                                                              unsigned int capacity,
                                                              unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.shipID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutByte(m_Wire.requestType);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutByte((unsigned char)m_Wire.response);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutByte((unsigned char)m_Wire.extra);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerRequestReturnedPacket::Decode(const unsigned char* buffer,
                                                              unsigned int size,
                                                              unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratchDword = 0;
    unsigned char scratchByte = 0;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    m_Wire.shipID = scratchDword;
    if (!stream.GetByte(scratchByte)) {
        return stream.GetError();
    }
    m_Wire.requestType = scratchByte;
    if (!stream.GetByte(scratchByte)) {
        return stream.GetError();
    }
    m_Wire.response = (signed char)scratchByte;
    if (!stream.GetByte(scratchByte)) {
        return stream.GetError();
    }
    m_Wire.extra = (signed char)scratchByte;
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// 0x06daa560 / 0x06daa6d0 -- ch3 0x32, byte, dword, dword, byte.
// ===========================================================================
// ch3 0x32 FLPACKET_CLIENT_REQUEST_CANCEL -- LAB_06daa560 / LAB_06daa6d0.
// byte, dword, dword, byte -- payload order; the leading field is the one-byte truncation
// recorded in rpc_payloads.h.
// ===========================================================================
unsigned int CClientRequestCancelPacket::Encode(unsigned char** bufferHolder,
                                                            unsigned int capacity,
                                                            unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutByte(m_Wire.eventType);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutDword(m_Wire.shipID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutDword(m_Wire.targetID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutByte(m_Wire.Field_0x0c);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CClientRequestCancelPacket::Decode(const unsigned char* buffer,
                                                            unsigned int size,
                                                            unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratchDword = 0;
    unsigned char scratchByte = 0;
    if (!stream.GetByte(scratchByte)) {
        return stream.GetError();
    }
    m_Wire.eventType = scratchByte;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    m_Wire.shipID = scratchDword;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    m_Wire.targetID = scratchDword;
    if (!stream.GetByte(scratchByte)) {
        return stream.GetError();
    }
    m_Wire.Field_0x0c = scratchByte;
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// 0x06da7fe0 / 0x06da8100 -- ch2 0x27, byte then dword.
// ===========================================================================
// ch2 0x27 FLPACKET_SERVER_REQUESTCREATESHIPRESP -- LAB_06da7fe0 / LAB_06da8100.
// byte then dword.
// ===========================================================================
unsigned int CServerRequestCreateShipRespPacket::Encode(unsigned char** bufferHolder,
                                                                   unsigned int capacity,
                                                                   unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutByte(m_Wire.success);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutDword(m_Wire.shipID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerRequestCreateShipRespPacket::Decode(const unsigned char* buffer,
                                                                   unsigned int size,
                                                                   unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratchDword = 0;
    unsigned char scratchByte = 0;
    if (!stream.GetByte(scratchByte)) {
        return stream.GetError();
    }
    m_Wire.success = scratchByte;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    m_Wire.shipID = scratchDword;
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// 0x06db12c0 / 0x06db13e0 -- ch3 0x25, dword then word.
// ===========================================================================
// ch3 0x25 FLPACKET_CLIENT_DBGDESTROYOBJECT -- LAB_06db12c0 / LAB_06db13e0.
// dword then word. No sender in release (only the ctor FUN_06da0f90 writes 0x30025; the
// dispatcher answers with an FDUMP), so only widths are known. The remaining two payload
// bytes are never touched.
// ===========================================================================
unsigned int CClientDebugDestroyObjectPacket::Encode(unsigned char** bufferHolder,
                                                              unsigned int capacity,
                                                              unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.Field_0x00);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutWord(m_Wire.Field_0x04);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CClientDebugDestroyObjectPacket::Decode(const unsigned char* buffer,
                                                              unsigned int size,
                                                              unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratchDword = 0;
    unsigned short scratchWord = 0;
    if (!stream.GetDword(scratchDword)) {
        return stream.GetError();
    }
    m_Wire.Field_0x00 = scratchDword;
    if (!stream.GetWord(scratchWord)) {
        return stream.GetError();
    }
    m_Wire.Field_0x04 = scratchWord;
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// 0x06daa0c0 -- ch2 0x2a, dword then FLOAT. Its DECODE slot is 0x06d95d40, the
// dword-pair family's decoder above; only the encoder is its own.
// ===========================================================================
// ch2 0x2a FLPACKET_SERVER_ADJUSTATTITUDE -- LAB_06daa0c0 encode only.
//
// The decoder slot is LAB_06d95d40, the dword-pair family's RPCDecodeWireDwordPair, so
// only the encoder is here. It equals the family's encoder LAB_06da9110 except that the
// second field moves through FLD/FSTP: m_Wire.attitude is a float.
// ===========================================================================
unsigned int CServerAdjustAttitudePacket::Encode(unsigned char** bufferHolder,
                                                            unsigned int capacity,
                                                            unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.vibeHandle);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutFloat(m_Wire.attitude);                                  // FLD / 06daa16a FSTP
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

// 0x06dabdf0 / 0x06dabf10 -- ch2 0x08, a dword and then eight bytes, skipping the hole
// at payload+0x04.
// ===========================================================================
// ch2 0x08 FLPACKET_SERVER_CHARSELECTVERIFIED -- LAB_06dabdf0 / LAB_06dabf10.
//
// The payload hole at +0x04 is absent from the wire: dword +0x00, then eight bytes from
// +0x08 (2 + 4 + 8 = 14 bytes). The encoder moves the eight bytes as a double through
// FLD/FSTP (which quiets a signalling NaN); the decoder reads them back as two plain
// dwords. Both reproduced.
// ===========================================================================
unsigned int CServerCharSelectVerifiedPacket::Encode(unsigned char** bufferHolder,
                                                                unsigned int capacity,
                                                                unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.vibeHandle);
    if (stream.Failed()) {
        return stream.GetError();
    }
    // payload+0x08..+0x0f, reserved in one advance of 8, then written without a second
    // check.
    if (!stream.Reserve(8, CRPCMarshalStream::ENCODE_OVERFLOW)) {
        return stream.GetError();
    }
    // Retail's FLD/FSTP double copy, kept so a signalling NaN is quieted as in retail.
    const void* doubleSource = &m_Wire.serverTimeLo;
    void* doubleDest = MarshalBuffer();
    __asm {
        mov eax, doubleSource
        fld qword ptr [eax]
        mov eax, doubleDest
        fstp qword ptr [eax]
    }
    m_MarshalPtr += 8u;
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerCharSelectVerifiedPacket::Decode(const unsigned char* buffer,
                                                                unsigned int size,
                                                                unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratch = 0;
    if (!stream.GetDword(scratch)) {
        return stream.GetError();
    }
    m_Wire.vibeHandle = scratch;
    // One eight-byte reservation, then both dwords out of that window; the second has no
    // bounds check of its own.
    if (!stream.Reserve(8, CRPCMarshalStream::DECODE_OVERRUN)) {
        return stream.GetError();
    }
    if (!stream.GetDwordUncounted(scratch)) {
        return stream.GetError();
    }
    m_Wire.serverTimeLo = scratch;
    if (!stream.GetDwordUncounted(scratch)) {
        return stream.GetError();
    }
    m_Wire.serverTimeHi = scratch;
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// 0x06db1670 / 0x06db17a0 -- a dword then one 128-byte run. ch3 0x2d only.
// ===========================================================================
// ch3 0x2d FLPACKET_CLIENT_DBGCONSOLE -- {dword, 128 raw bytes}.
// Encoder LAB_06db1670 (122 instructions), decoder LAB_06db17a0 (108).
//
// The pair is unshared (.rdata:06db5db8 / 06db5dbc are its only referents). Two other
// bodies do serve two types each: LAB_06daf830 (ch3 0x3a and 0x06) and LAB_06dacca0 (ch2
// 0x48 and ch3 0x36), both in rpc_wire_varlen.cpp.
//
// The 128 bytes are one reservation and one copy, not 32 dword fields, so a short buffer
// fails before any byte is written. The trailing FUN_06da13c0 footer cannot fail.
// ===========================================================================
unsigned int CClientDebugConsolePacket::Encode(unsigned char** bufferHolder,
                                                        unsigned int capacity,
                                                        unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.Field_0x00);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutBytes(m_Wire.text, 128u);                             // / 06db1728
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

// LAB_06db17a0 -- Decode. The mirror, with DECODE_OVERRUN (0x17); its length excludes the
// two routing bytes the dispatcher consumed, so the stats tail adds 2 back.
unsigned int CClientDebugConsolePacket::Decode(const unsigned char* buffer,
                                                        unsigned int size, unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratch = 0;
    if (!stream.GetDword(scratch)) {
        return stream.GetError();
    }
    m_Wire.Field_0x00 = scratch;
    if (!stream.GetBytes(m_Wire.text, 128u)) {                      // 06db1815 / 06db1846
        return stream.GetError();
    }
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}
