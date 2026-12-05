// Encode and Decode slots of nine channel-3 (client to server) packet types: LOGIN,
// MUNCOLLISION, OBJCOLLISION, REQADDITEM, REQMODIFYITEM, SAVEGAME, MINEASTEROID, REQUEST_EVENT,
// CREATENEWCHAR and DBGCREATESHIP.
//
// Retail: rpclocal.dll, the codec slots of the packet classes.

#include "Containers.h"
#include "Payloads.h"
#include "PacketClasses.h"
#include "Port/BitCast.h"

#include <new>
#include <cstring>
#include <cwchar>

// Slot addresses come from the vtable the constructor publishes; its last vtable store is
// the one that counts (13 of the 162 constructors first store the base vtable, e.g. ch3
// 0x03 MUNCOLLISION writes PTR_FUN_06db4fbc before PTR_FUN_06db5b54).
//
//   ch3 0x01 LOGIN            vtable 06db5ca4  enc LAB_06dafb10  dec FUN_06dafd40
//   ch3 0x03 MUNCOLLISION     vtable 06db5b54  enc LAB_06dae280  dec LAB_06dae430
//   ch3 0x0c OBJCOLLISION     vtable 06db5b74  enc LAB_06dae770  dec LAB_06dae910
//   ch3 0x18 REQADDITEM       vtable 06db4054  enc LAB_06d99d90  dec LAB_06d99f80
//   ch3 0x1a REQMODIFYITEM    vtable 06db4070  enc LAB_06d9a220  dec LAB_06d9a410
//   ch3 0x1e SAVEGAME         vtable 06db40a8  enc LAB_06d9a800  dec LAB_06d9a950
//   ch3 0x20 MINEASTEROID     vtable 06db5b84  enc LAB_06daeac0  dec LAB_06daeca0
//   ch3 0x31 REQUEST_EVENT    vtable 06db5dd4  enc LAB_06daa240  dec LAB_06daa3e0
//   ch3 0x39 CREATENEWCHAR    vtable 06db5c74  enc LAB_06daf410  dec LAB_06daf5b0
//
// ===========================================================================
// REQADDITEM and REQMODIFYITEM have opcode-identical bodies that differ only in which
// payload dword they load: the three dwords at packet+0x20 / +0x24 / +0x28 go out as
// (0x20, 0x24, 0x28) for REQADDITEM and (0x28, 0x20, 0x24) for REQMODIFYITEM, and the
// trailing block's length is packet+0x28 in one and packet+0x24 in the other. The decoders
// carry the same permutation, matching the senders' layouts (hardpointSize at payload+0x08
// vs +0x04).
//
// ch2 0x55 OBJECTCARGOUPDATE and ch2 0x57 SET_MUSIC are another equal-length pair, but
// genuinely different field lists (WireChannel2.cpp).
// ===========================================================================

// Helpers local to this file.
namespace
{
    // Inline wcslen (retail calls MSVCRT), avoiding _CRT_SECURE_NO_WARNINGS.
    unsigned int RPCWideLength(const wchar_t* text) {
        unsigned int length = 0;
        if (text == nullptr) {
            return 0;
        }
        while (text[length] != 0) {
            ++length;
        }
        return length;
    }
} // namespace


// ===========================================================================
// ch3 0x01 FLPACKET_CLIENT_LOGIN -- LAB_06dafb10 (220) / FUN_06dafd40 (197).
//
// Wire: { byte createFlag, byte lenA, byte lenB, lenA wide chars, lenB wide chars }.
//
// Retail quirks, reproduced:
//  * the two lengths are wcslen truncated to a byte, NUL not counted: a 256-character
//    name travels as no name;
//  * the encoder lowercases the account name in the packet itself (_wcslwr), so a second
//    Encode sees the lowered text; the password is not lowered.
//
// The decoder zeroes both buffers first (0x402 bytes from packet+0x20) and NUL-terminates
// each string after the copy.
// ===========================================================================
unsigned int CClientLoginPacket::Encode(unsigned char** bufferHolder,
                                                   unsigned int capacity, unsigned int* outLength) {
    RPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    if (!stream.PutByte(m_Wire.createFlag)) {                               // 06dafb86/06dafb92
        return stream.GetError();
    }
    // Both lengths kept as bytes.
    const unsigned char lenA =
        (unsigned char)(RPCWideLength(m_Wire.accountName) & 0xff);
    const unsigned char lenB =
        (unsigned char)(RPCWideLength(m_Wire.password) & 0xff);
    if (!stream.PutByte(lenA)) {                                          // 06dafbe1
        return stream.GetError();
    }
    if (!stream.PutByte(lenB)) {                                          // 06dafc10
        return stream.GetError();
    }
    if (lenA != 0) {                                                      // 06dafc17
        // MSVCRT _wcslwr (IAT .rdata:06db320c), on the packet itself.
        _wcslwr(m_Wire.accountName);
        if (!stream.PutBytes(m_Wire.accountName, (unsigned int)lenA * 2)) {   // 06dafc63
            return stream.GetError();
        }
    }
    if (lenB != 0) {                                                      // 06dafc7b
        if (!stream.PutBytes(m_Wire.password, (unsigned int)lenB * 2)) {      // 06dafcc1
            return stream.GetError();
        }
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CClientLoginPacket::Decode(const unsigned char* buffer, unsigned int size,
                                                   unsigned int* outLength) {
    RPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    // 0x402 bytes from packet+0x20: both wide buffers and createFlag, which the read below
    // overwrites.
    ::memset(m_Wire.accountName, 0, 0x402);
    if (!stream.GetByte(m_Wire.createFlag)) {                               // 06dafdba
        return stream.GetError();
    }
    unsigned char lenA = 0;
    if (!stream.GetByte(lenA)) {                                          // 06dafde5
        return stream.GetError();
    }
    unsigned char lenB = 0;
    if (!stream.GetByte(lenB)) {                                          // 06dafe08
        return stream.GetError();
    }
    if (lenA != 0) {                                                      // 06dafe13
        if (!stream.GetBytes(m_Wire.accountName, (unsigned int)lenA * 2)) {   // 06dafe49
            return stream.GetError();
        }
        m_Wire.accountName[lenA] = L'\0';
    }
    if (lenB != 0) {                                                      // 06dafe6e
        if (!stream.GetBytes(m_Wire.password, (unsigned int)lenB * 2)) {      // 06dafeae
            return stream.GetError();
        }
        m_Wire.password[lenB] = L'\0';
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch3 0x03 FLPACKET_CLIENT_MUNCOLLISION -- LAB_06dae280 (168) / LAB_06dae430 (158).
// Flat: dword, dword, dword, WORD, Vector. The word is the only 2-byte field and it
// leaves payload+0x0e as a hole neither side touches.
// ===========================================================================
unsigned int CClientMunitionCollisionPacket::Encode(unsigned char** bufferHolder,
                                                          unsigned int capacity,
                                                          unsigned int* outLength) {
    RPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.projectileArchID);
    stream.PutDword(m_Wire.attackerID);
    stream.PutDword(m_Wire.objectID);
    stream.PutWord(m_Wire.subObjID);
    // The three-dword copier FUN_06d8f510, via a stack temp.
    stream.PutDword(*reinterpret_cast<const unsigned int*>(&m_Wire.hitPosX));
    stream.PutDword(*reinterpret_cast<const unsigned int*>(&m_Wire.hitPosY));
    stream.PutDword(*reinterpret_cast<const unsigned int*>(&m_Wire.hitPosZ));
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CClientMunitionCollisionPacket::Decode(const unsigned char* buffer,
                                                          unsigned int size,
                                                          unsigned int* outLength) {
    RPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.GetDword(m_Wire.projectileArchID);
    stream.GetDword(m_Wire.attackerID);
    stream.GetDword(m_Wire.objectID);
    stream.GetWord(m_Wire.subObjID);
    // FUN_06d8f510 into packet+0x30.
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.hitPosX));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.hitPosY));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.hitPosZ));
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch3 0x0c FLPACKET_CLIENT_OBJCOLLISION -- LAB_06dae770 (186) / LAB_06dae910 (151).
// dword, WORD, dword, WORD, float. Both 2-byte fields leave a 2-byte hole behind them
// in the struct and neither hole reaches the wire.
// ===========================================================================
unsigned int CClientObjectCollisionPacket::Encode(unsigned char** bufferHolder,
                                                          unsigned int capacity,
                                                          unsigned int* outLength) {
    RPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.objectID);
    stream.PutWord(m_Wire.subObjID);
    stream.PutDword(m_Wire.targetObjectID);
    stream.PutWord(m_Wire.targetSubObjID);
    // FLD/FSTP in retail.
    stream.PutFloat(BitCast<float>(m_Wire.damageBits));
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CClientObjectCollisionPacket::Decode(const unsigned char* buffer,
                                                          unsigned int size,
                                                          unsigned int* outLength) {
    RPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.GetDword(m_Wire.objectID);
    stream.GetWord(m_Wire.subObjID);
    stream.GetDword(m_Wire.targetObjectID);
    stream.GetWord(m_Wire.targetSubObjID);
    // Read back as a plain dword, not through the x87 stack.
    stream.GetDword(m_Wire.damageBits);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch3 0x18 FLPACKET_CLIENT_REQADDITEM -- LAB_06d99d90 (221) / LAB_06d99f80 (186).
// Wire order: archID, count, health, mounted, hardpointSize, hardpointSize bytes.
// See the permutation note at the head of this file before touching the order.
// ===========================================================================
unsigned int CClientRequestAddItemPacket::Encode(unsigned char** bufferHolder,
                                                        unsigned int capacity,
                                                        unsigned int* outLength) {
    RPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.archID);                                         // packet+0x20
    stream.PutDword((unsigned int)m_Wire.count);                            // packet+0x24
    stream.PutFloat(m_Wire.health);                                         // packet+0x2c
    stream.PutByte(m_Wire.mounted);                                        // packet+0x30
    stream.PutDword(m_Wire.hardpointSize);                                  // packet+0x28
    if (stream.Failed()) {
        return stream.GetError();
    }
    // A zero length skips the block.
    if (m_Wire.hardpointSize != 0) {
        if (!stream.PutBytes(m_Wire.hardpoint, m_Wire.hardpointSize)) {       // 06d99f02
            return stream.GetError();
        }
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CClientRequestAddItemPacket::Decode(const unsigned char* buffer,
                                                        unsigned int size, unsigned int* outLength) {
    RPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.GetDword(m_Wire.archID);
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.count));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.health));
    stream.GetByte(m_Wire.mounted);
    stream.GetDword(m_Wire.hardpointSize);
    if (stream.Failed()) {
        return stream.GetError();
    }
    // Retail allocates unconditionally, before the byte run's bounds check; the packet's
    // destructor frees it.
    m_Wire.hardpoint = static_cast<char*>(
        ::operator new(m_Wire.hardpointSize, std::nothrow));                // bare
    if (!stream.GetBytes(m_Wire.hardpoint, m_Wire.hardpointSize)) {           // 06d9a0d6
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch3 0x1a FLPACKET_CLIENT_REQMODIFYITEM -- LAB_06d9a220 (221) / LAB_06d9a410 (186).
// Same shape, different order: equipID, count, health, mounted, hardpointSize, block.
// ===========================================================================
unsigned int CClientRequestModifyItemPacket::Encode(unsigned char** bufferHolder,
                                                           unsigned int capacity,
                                                           unsigned int* outLength) {
    RPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.equipID);                                        // packet+0x28
    stream.PutDword((unsigned int)m_Wire.count);                            // packet+0x20
    stream.PutFloat(m_Wire.health);                                         // packet+0x2c
    stream.PutByte(m_Wire.mounted);                                        // packet+0x30
    stream.PutDword(m_Wire.hardpointSize);                                  // packet+0x24
    if (stream.Failed()) {
        return stream.GetError();
    }
    if (m_Wire.hardpointSize != 0) {                                        // 06d9a35b
        if (!stream.PutBytes(m_Wire.hardpoint, m_Wire.hardpointSize)) {       // 06d9a392
            return stream.GetError();
        }
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CClientRequestModifyItemPacket::Decode(const unsigned char* buffer,
                                                           unsigned int size,
                                                           unsigned int* outLength) {
    RPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.GetDword(m_Wire.equipID);
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.count));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.health));
    stream.GetByte(m_Wire.mounted);
    stream.GetDword(m_Wire.hardpointSize);
    if (stream.Failed()) {
        return stream.GetError();
    }
    m_Wire.hardpoint = static_cast<char*>(
        ::operator new(m_Wire.hardpointSize, std::nothrow));                // bare
    if (!stream.GetBytes(m_Wire.hardpoint, m_Wire.hardpointSize)) {           // 06d9a566
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch3 0x1e FLPACKET_CLIENT_SAVEGAME -- LAB_06d9a800 (133) / LAB_06d9a950 (128).
//
// { dword descriptionCount, 2*descriptionCount bytes }. The 0x200-byte CHARACTER_ID at
// payload+0x000 is not serialized by either side -- retail's wire format. The count is in
// wide characters.
// ===========================================================================
unsigned int CClientSaveGamePacket::Encode(unsigned char** bufferHolder,
                                                      unsigned int capacity,
                                                      unsigned int* outLength) {
    RPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    if (!stream.PutDword(m_Wire.descriptionCount)) {                        // 06d9a875
        return stream.GetError();
    }
    if (m_Wire.descriptionCount != 0) {                                     // 06d9a88a
        if (!stream.PutBytes(m_Wire.description,
                             m_Wire.descriptionCount * 2)) {               // 06d9a8d3
            return stream.GetError();
        }
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CClientSaveGamePacket::Decode(const unsigned char* buffer,
                                                      unsigned int size, unsigned int* outLength) {
    RPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    if (!stream.GetDword(m_Wire.descriptionCount)) {                        // 06d9a9c1
        return stream.GetError();
    }
    if (m_Wire.descriptionCount != 0) {                                     // 06d9a9c7
        m_Wire.description = static_cast<wchar_t*>(
            ::operator new(m_Wire.descriptionCount * 2, std::nothrow));    // bare
        if (!stream.GetBytes(m_Wire.description,
                             m_Wire.descriptionCount * 2)) {               // 06d9aa1f
            return stream.GetError();
        }
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch3 0x20 FLPACKET_CLIENT_MINEASTEROID -- LAB_06daeac0 (202) / LAB_06daeca0 (160).
// dword, Vector, dword, dword, dword.
// ===========================================================================
unsigned int CClientMineAsteroidPacket::Encode(unsigned char** bufferHolder,
                                                          unsigned int capacity,
                                                          unsigned int* outLength) {
    RPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.systemID);
    // FUN_06d8f510 copies a stack temp out in index order (the temp's load order is the
    // compiler's, not the wire order).
    stream.PutFloat(m_Wire.positionX);
    stream.PutFloat(m_Wire.positionY);
    stream.PutFloat(m_Wire.positionZ);
    stream.PutDword(m_Wire.lootID);
    stream.PutDword(m_Wire.secondaryLoot);
    stream.PutDword(m_Wire.quantity);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CClientMineAsteroidPacket::Decode(const unsigned char* buffer,
                                                          unsigned int size,
                                                          unsigned int* outLength) {
    RPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.GetDword(m_Wire.systemID);
    // FUN_06d8f510 into packet+0x24.
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.positionX));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.positionY));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.positionZ));
    stream.GetDword(m_Wire.lootID);
    stream.GetDword(m_Wire.secondaryLoot);
    stream.GetDword(m_Wire.quantity);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch3 0x31 FLPACKET_CLIENT_REQUEST_EVENT -- LAB_06daa240 (185) / LAB_06daa3e0 (151).
// byte, dword, dword, dword, byte.
// ===========================================================================
unsigned int CClientRequestEventPacket::Encode(unsigned char** bufferHolder,
                                                           unsigned int capacity,
                                                           unsigned int* outLength) {
    RPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutByte(m_Wire.eventType);
    stream.PutDword(m_Wire.shipID);
    stream.PutDword(m_Wire.targetID);
    stream.PutDword(m_Wire.secondID);
    stream.PutByte(m_Wire.flag);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CClientRequestEventPacket::Decode(const unsigned char* buffer,
                                                           unsigned int size,
                                                           unsigned int* outLength) {
    RPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.GetByte(m_Wire.eventType);
    stream.GetDword(m_Wire.shipID);
    stream.GetDword(m_Wire.targetID);
    stream.GetDword(m_Wire.secondID);
    stream.GetByte(m_Wire.flag);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch3 0x39 FLPACKET_CLIENT_CREATENEWCHAR -- LAB_06daf410 (180) / LAB_06daf5b0 (163).
//
// { word NameLength, NameLength wide chars, dword, dword, dword, dword }. The name goes
// through FUN_06da14f0 / FUN_06da1580 (PutWideString / GetWideString), the module's only
// users: word length without the NUL, a JC bounds test that rejects a string exactly
// filling the buffer, and -- for a zero length -- a buffer pointer left un-advanced (see
// Transport.h and docs/re/packet_format_quirks.md).
// ===========================================================================
unsigned int CClientCreateNewCharacterPacket::Encode(unsigned char** bufferHolder,
                                                           unsigned int capacity,
                                                           unsigned int* outLength) {
    RPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    if (!stream.PutWideString(m_Wire.name)) {                               // 06daf465 FUN_06da14f0
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }
    stream.PutDword(m_Wire.factionID);
    stream.PutDword(m_Wire.baseID);
    stream.PutDword(m_Wire.packageID);
    stream.PutDword(m_Wire.pilotID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CClientCreateNewCharacterPacket::Decode(const unsigned char* buffer,
                                                           unsigned int size,
                                                           unsigned int* outLength) {
    RPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    wchar_t* name = nullptr;
    if (!stream.GetWideString(name)) {                                    // 06daf5ff FUN_06da1580
        return RPCMarshalStream::DECODE_OVERRUN;
    }
    // Retail guards the wcscpy against the null an empty string leaves; the destination
    // then keeps whatever it held.
    if (name != nullptr) {
        // Retail quirk: unbounded wcscpy. The wire length is a word, so a name longer than
        // the 0x40-wchar_t field runs over the four dwords (which the reads below then
        // overwrite) and on past the end of the packet.
        wcscpy(m_Wire.name, name);
        ::operator delete(name);
    }
    stream.GetDword(m_Wire.factionID);
    stream.GetDword(m_Wire.baseID);
    stream.GetDword(m_Wire.packageID);
    stream.GetDword(m_Wire.pilotID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch3 0x22 FLPACKET_CLIENT_DBGCREATESHIP -- LAB_06db0560 (+0x04) and LAB_06db0b30 (+0x08), the
// slots of vtable PTR_FUN_06db5d54 (set by ctor FUN_06da0e20 with routing header 0x30022;
// dtor FUN_06db0500). The layout is set out on PayloadClientDbgCreateShip in Payloads.h.
//
// Encode's arg1 is a pointer TO the buffer pointer; decode's arg1 IS the buffer.
//
// No quantizer: every field travels at its natural width; the two Vectors and the Quaternion
// go out as raw dwords through the plain 3- and 4-dword copiers.
//
// The zero-count shortcut is in both directions: each of the four blocks is skipped on a zero
// COUNT, so it consumes no bytes and, on the decode side, allocates nothing and leaves the
// pointer as the constructor left it.
// ===========================================================================

// ===========================================================================
// ch3 0x22 FLPACKET_CLIENT_DBGCREATESHIP -- LAB_06db0560 / LAB_06db0b30, slots +0x04
// and +0x08 of PTR_FUN_06db5d54 (ctor FUN_06da0e20, routing header 0x30022). The payload
// layout is on PayloadClientDbgCreateShip in Payloads.h.
//
// This type has no sender in the release image, so the codecs are reachable only from
// the network Encode/Decode path, never from the single-player queue.
// ===========================================================================
// LAB_06db0560 -- DBGCREATESHIP, packet vtable +0x04.
unsigned int CClientDebugCreateShipPacket::Encode(unsigned char** bufferHolder,
                                                           unsigned int capacity,
                                                           unsigned int* outLength) {
    RPCMarshalStream stream(*this, *bufferHolder, capacity);
    // The two routing bytes; the cursor starts at 2.
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));

    // Five plain dwords.
    if (!stream.PutDword(m_Wire.Field_0x00) ||
        !stream.PutDword(m_Wire.Field_0x04) ||
        !stream.PutDword(m_Wire.Field_0x08) ||
        !stream.PutDword(m_Wire.Field_0x0c) ||
        !stream.PutDword(m_Wire.Field_0x10)) {
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }

    // Two twelve-byte runs through FUN_06d8f510 (a plain three-dword move), in memory order.
    if (!stream.PutBytes(&m_Wire.Field_0x14, (unsigned int)sizeof(Vector)) ||
        !stream.PutBytes(&m_Wire.Field_0x20, (unsigned int)sizeof(Vector))) {
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }
    // Sixteen bytes through FUN_06d8f4f0, the four-dword move.
    if (!stream.PutBytes(&m_Wire.orientation, (unsigned int)sizeof(Quaternion))) {
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }
    if (!stream.PutDword(m_Wire.Field_0x3c)) {
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }

    // The wide name -- the CHARACTER count, then count*2 bytes. Retail does not null-check
    // the pointer.
    if (!stream.PutDword(m_Wire.nameCharCount)) {
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }
    if (m_Wire.nameCharCount != 0 &&
        !stream.PutBytes(m_Wire.nameChars, m_Wire.nameCharCount * 2)) {
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }

    // Two BYTE blocks, count then bytes.
    if (!stream.PutDword(m_Wire.blockASize)) {
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }
    if (m_Wire.blockASize != 0 && !stream.PutBytes(m_Wire.blockA, m_Wire.blockASize)) {
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }
    if (!stream.PutDword(m_Wire.blockBSize)) {
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }
    if (m_Wire.blockBSize != 0 && !stream.PutBytes(m_Wire.blockB, m_Wire.blockBSize)) {
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }

    // Four more plain dwords.
    if (!stream.PutDword(m_Wire.Field_0x50) ||
        !stream.PutDword(m_Wire.Field_0x54) ||
        !stream.PutDword(m_Wire.Field_0x58) ||
        !stream.PutDword(m_Wire.Field_0x5c)) {
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }

    // The dword array -- the ELEMENT count, then count*4 bytes.
    if (!stream.PutDword(m_Wire.dwordArrayCount)) {
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }
    if (m_Wire.dwordArrayCount != 0 &&
        !stream.PutBytes(m_Wire.dwordArray, m_Wire.dwordArrayCount * 4)) {
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }

    *outLength = stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See PacketWireStats.
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

// LAB_06db0b30 -- DBGCREATESHIP, packet vtable +0x08.
//
// Retail allocates each block BEFORE the bounds check that guards the copy and stores the
// pointer at once; the packet's destructor FUN_06db0500 frees it, so a half-decoded packet
// still releases cleanly.
unsigned int CClientDebugCreateShipPacket::Decode(const unsigned char* buffer,
                                                           unsigned int size,
                                                           unsigned int* outLength) {
    // The buffer is taken WITHOUT a dereference; the routing word is already gone.
    RPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);

    if (!stream.GetDword(m_Wire.Field_0x00) ||
        !stream.GetDword(m_Wire.Field_0x04) ||
        !stream.GetDword(m_Wire.Field_0x08) ||
        !stream.GetDword(m_Wire.Field_0x0c) ||
        !stream.GetDword(m_Wire.Field_0x10)) {
        return RPCMarshalStream::DECODE_OVERRUN;
    }

    if (!stream.GetBytes(&m_Wire.Field_0x14, (unsigned int)sizeof(Vector)) ||
        !stream.GetBytes(&m_Wire.Field_0x20, (unsigned int)sizeof(Vector))) {
        return RPCMarshalStream::DECODE_OVERRUN;
    }
    if (!stream.GetBytes(&m_Wire.orientation, (unsigned int)sizeof(Quaternion))) {
        return RPCMarshalStream::DECODE_OVERRUN;
    }
    if (!stream.GetDword(m_Wire.Field_0x3c)) {
        return RPCMarshalStream::DECODE_OVERRUN;
    }

    // The wide name.
    if (!stream.GetDword(m_Wire.nameCharCount)) {
        return RPCMarshalStream::DECODE_OVERRUN;
    }
    if (m_Wire.nameCharCount != 0) {
        const unsigned int nameBytes = m_Wire.nameCharCount * 2;
        m_Wire.nameChars = static_cast<wchar_t*>(
            ::operator new(nameBytes, std::nothrow));              // untested
        if (!stream.GetBytes(m_Wire.nameChars, nameBytes)) {
            return RPCMarshalStream::DECODE_OVERRUN;
        }
    }

    // The two byte blocks.
    if (!stream.GetDword(m_Wire.blockASize)) {
        return RPCMarshalStream::DECODE_OVERRUN;
    }
    if (m_Wire.blockASize != 0) {
        m_Wire.blockA = ::operator new(m_Wire.blockASize, std::nothrow);    // untested
        if (!stream.GetBytes(m_Wire.blockA, m_Wire.blockASize)) {
            return RPCMarshalStream::DECODE_OVERRUN;
        }
    }
    if (!stream.GetDword(m_Wire.blockBSize)) {
        return RPCMarshalStream::DECODE_OVERRUN;
    }
    if (m_Wire.blockBSize != 0) {
        m_Wire.blockB = ::operator new(m_Wire.blockBSize, std::nothrow);    // untested
        if (!stream.GetBytes(m_Wire.blockB, m_Wire.blockBSize)) {
            return RPCMarshalStream::DECODE_OVERRUN;
        }
    }

    if (!stream.GetDword(m_Wire.Field_0x50) ||
        !stream.GetDword(m_Wire.Field_0x54) ||
        !stream.GetDword(m_Wire.Field_0x58) ||
        !stream.GetDword(m_Wire.Field_0x5c)) {
        return RPCMarshalStream::DECODE_OVERRUN;
    }

    // The dword array.
    if (!stream.GetDword(m_Wire.dwordArrayCount)) {
        return RPCMarshalStream::DECODE_OVERRUN;
    }
    if (m_Wire.dwordArrayCount != 0) {
        const unsigned int arrayBytes = m_Wire.dwordArrayCount * 4;
        m_Wire.dwordArray = static_cast<unsigned int*>(
            ::operator new(arrayBytes, std::nothrow));               // untested
        if (!stream.GetBytes(m_Wire.dwordArray, arrayBytes)) {
            return RPCMarshalStream::DECODE_OVERRUN;
        }
    }

    *outLength = stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See PacketWireStats.
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}
