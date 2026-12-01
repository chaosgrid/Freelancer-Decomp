// Encode and Decode slots of the variable-length packet types: the wire length is read out of
// the packet (a string length, a list size or a block size) and written as a leading count.
//
// Retail: rpclocal.dll, the codec slots of the packet classes.

#include "rpc_containers.h"
#include "rpc_payloads.h"
#include "rpc_packet_classes.h"

#include <new>

// Retail Encode/Decode pairs whose wire length is read out of the packet (a strlen, a list
// size, a block size) and written as a leading count. Two pairs of types share a body:
//
//   .rdata:06db5c88  addr .text:LAB_06daf830   <- ch3 0x3a DESTROYCHAR   (ctor 06da0bcd)
//   .rdata:06db5c8c  addr .text:LAB_06daf970
//   .rdata:06db5c98  addr .text:LAB_06daf830   <- ch3 0x06 SELECTCHARACTER (ctor 06da0bfd)
//   .rdata:06db5c9c  addr .text:LAB_06daf970
//
//   .rdata:06db52b0  addr .text:LAB_06dacca0   <- ch2 0x48 SETCOLLISIONGROUPS (ctor 06d9e915)
//   .rdata:06db52b4  addr .text:LAB_06dacd70
//   .rdata:06db5df8  addr .text:LAB_06dacca0   <- ch3 0x36 REQCOLLISIONGROUPS (ctor 06da1115)
//   .rdata:06db5dfc  addr .text:LAB_06dacd70
//
// Constructors with an SEH frame (owning a std::list or std::string: ch2 0x2b, ch2 0x48,
// ch3 0x36) keep `this` in ESI, so their routing-id store reads [ESI + 0xc] rather than
// [EAX + 0xc]; all 162 types store a distinct id.
//
// The routing dword at packet+0x0c is the byte image of opcode word (+0x0c), channel byte
// (+0x0e) and a spare byte (+0x0f) nothing reads: 0x30005 is `05 00 03 00`.
//
// Single-player: in SP a packet is queued by pointer and neither slot is ever called.

// ===========================================================================
// ch3 0x06 FLPACKET_CLIENT_SELECTCHARACTER and ch3 0x3a FLPACKET_CLIENT_DESTROYCHAR --
// LAB_06daf830 (133 instructions) / LAB_06daf970 (118).
//
// Both types are operator new(0x220) (factories 06da00c0, 06da01c0), so the payload is the
// 0x200-byte CHARACTER_ID; the dump slot (LAB_06dafab0) prints it as "   Character: ".
//
// Wire format { word length; char Text[length] }: strlen of the payload, no terminator and
// no fixed run (unlike ch3 0x2d DBGCONSOLE's 128-byte block). The length is truncated to
// 16 bits before both the cursor bump and the copy (unreachable for a 0x200-byte field).
// ===========================================================================
unsigned int CRPCCharacterIDPacket::Encode(unsigned char** bufferHolder, unsigned int capacity,
                                           unsigned int* outLength) {
    const char* name = m_CharacterID;

    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));

    // Unbounded strlen over the payload, as retail's.
    unsigned int length = 0;
    while (name[length] != '\0') {
        ++length;
    }
    const unsigned short wireLength = (unsigned short)(length & 0xffffu);

    stream.PutWord(wireLength);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutBytes(name, (unsigned int)wireLength);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

// LAB_06daf970 -- Decode (DECODE_OVERRUN 0x17).
//
// Retail bug, reproduced: the wire length is checked only against the input buffer, never
// against the 0x200-byte payload, so a datagram longer than 0x220 bytes writes past the
// packet (copy and terminator).
unsigned int CRPCCharacterIDPacket::Decode(const unsigned char* buffer, unsigned int size,
                                           unsigned int* outLength) {
    char* name = m_CharacterID;

    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned short wireLength = 0;
    if (!stream.GetWord(wireLength)) {                                 // 06daf9bb / 06daf9db
        return stream.GetError();
    }
    const unsigned int length = (unsigned int)wireLength;
    if (!stream.GetBytes(name, length)) {                              // 06daf9ee / 06dafa1b
        return stream.GetError();
    }
    name[length] = '\0';
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x48 FLPACKET_SERVER_SETCOLLISIONGROUPS and ch3 0x36 FLPACKET_CLIENT_
// REQCOLLISIONGROUPS -- LAB_06dacca0 (83 instructions) / LAB_06dacd70 (82).
//
// Both are operator new(0x2c): the 0x0c payload is one retail std::list header
// (CRPCCollisionGroupList, rpc_containers.h), built by the packet constructor.
//
// Each slot is one call, FUN_06d8f530 (encode) / FUN_06d8f5e0 (decode); both receive the
// slot's three arguments but read none of them (everything goes through the packet).
//
// Wire format { word count; { word id; float health; } count times }:
//   * count is the list header's size (low word), but the loop is driven by the list
//     itself, not by that count; both kept as retail wrote them;
//   * per node: the low word of the value's +0x00 only, and the health as a raw float
//     (FLD/FSTP). No quantizer on this pair, unlike the
//     CREATESHIP/CREATESOLAR header codec which sends the same node type through a
//     255.0 scale.
// ===========================================================================
unsigned int CRPCCollisionGroupPacket::Encode(unsigned char** bufferHolder,
                                              unsigned int capacity, unsigned int* outLength) {
    const CRPCCollisionGroupList* list = &m_Wire;   // FUN_06d8f7d0

    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));

    // FUN_06d8f530 begins here.
    const unsigned short count = (unsigned short)(list->m_Size & 0xffffu);
    stream.PutWord(count);                                             // / 06d8f55b
    if (stream.Failed()) {
        return stream.GetError();
    }
    // A zero count skips the walk, as does an empty list. The dummy is dereferenced
    // untested; a non-zero count means it was built.
    if (count != 0) {
        const RPCCollisionGroupNode* node = list->m_Head->next;
        while (node != list->m_Head) {
            stream.PutWord((unsigned short)(node->id & 0xffffu));
            if (stream.Failed()) {
                return stream.GetError();
            }
            // FLD/FSTP of a single-precision slot is a bit-exact 4-byte move.
            stream.PutDword(node->healthBits);                         // / 06d8f5bc
            if (stream.Failed()) {
                return stream.GetError();
            }
            node = node->next;
        }
    }

    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

// LAB_06dacd70 / FUN_06d8f5e0 -- Decode.
//
// The payload's own list is erased first (COMMON.DLL std::list::erase), so a decode starts
// from an empty list; each node is spliced in by retail's own inline code.
//
// Retail copy-constructs every node value (FUN_06d85500) from eight uninitialised stack
// bytes, then overwrites +0x04 fully but only the low word of +0x00, so the high half of
// every decoded CollisionGroupDesc::Id is stack residue. The port zeroes it (safety fix,
// docs/deviations.md "indeterminate stack bytes are written as zeros").
unsigned int CRPCCollisionGroupPacket::Decode(const unsigned char* buffer, unsigned int size,
                                              unsigned int* outLength) {
    CRPCCollisionGroupList* list = &m_Wire;   // FUN_06d8f7d0

    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    // FUN_06d8f5e0 begins here: erase(begin, end).
    RPCCollisionGroupListAssign(list, nullptr, 0u);
    unsigned short count = 0;
    if (!stream.GetWord(count)) {                                      // 06d8f606 / 06d8f629
        return stream.GetError();
    }
    for (unsigned int index = 0; index < (unsigned int)count; ++index) {
        // COMMON.DLL list _Buynode; the node is used untested.
        RPCCollisionGroupNode* newNode =
            static_cast<RPCCollisionGroupNode*>(::operator new(sizeof(RPCCollisionGroupNode),
                                                               std::nothrow));
        RPCCollisionGroupNode* dummy = list->m_Head;
        RPCCollisionGroupNode* tail = dummy->prev;
        newNode->next = dummy;
        newNode->prev = tail;
        dummy->prev = newNode;
        tail->next = newNode;
        // Retail's FUN_06d85500 copies eight uninitialised bytes here.
        newNode->id = 0;
        newNode->healthBits = 0;
        ++list->m_Size;

        unsigned short id = 0;
        if (!stream.GetWord(id)) {                                     // 06d8f68c / 06d8f6ac
            return stream.GetError();
        }
        newNode->id = (unsigned int)id;                            // low word only
        unsigned int health = 0;
        if (!stream.GetDword(health)) {                                // 06d8f6be / 06d8f6db
            return stream.GetError();
        }
        newNode->healthBits = health;
    }

    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// 0x06dabbb0 / 0x06dabd00 -- ch2 0x45 SET_MISSION_MESSAGE, { dword type; dword
// textSize; bytes }. The payload's LAST field leads on the wire; see the .cpp.
// ===========================================================================
// ch2 0x45 FLPACKET_SERVER_SET_MISSION_MESSAGE -- LAB_06dabbb0 / LAB_06dabd00.
// Vtable 06db516c (ctor 06d9d9b0, header 0x20045). Payload 0x0c {textSize, textBuffer,
// type}.
//
// The wire order is not the struct order: type (payload+0x08) goes out first, then the
// size and that many bytes of the text. The decoder reads the size/bytes pair with
// FUN_06da1620 (RPCGetSizedBlock, allocation before the second bounds check included).
// ===========================================================================
unsigned int CServerSetMissionMessagePacket::Encode(unsigned char** bufferHolder,
                                                                 unsigned int capacity,
                                                                 unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.type);                                  // / 06dabc21
    if (stream.Failed()) {
        return stream.GetError();
    }
    RPCPutSizedBlock(stream, m_Wire.textSize, m_Wire.textBuffer);          // / 06dabc5a
    if (stream.Failed()) {
        return stream.GetError();                                      // / 06dabc6a
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerSetMissionMessagePacket::Decode(const unsigned char* buffer,
                                                                 unsigned int size,
                                                                 unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratch = 0;
    if (!stream.GetDword(scratch)) {                                   // 06dabd47 / 06dabd62
        return stream.GetError();
    }
    m_Wire.type = scratch;
    // Retail quirk: the pointer is overwritten without freeing what the payload held (only
    // the destructor FUN_06d9d9e0 frees it), so a second decode leaks.
    if (!RPCGetSizedBlock(stream, m_Wire.textSize, m_Wire.textBuffer)) {
        return stream.GetError();                                      // FUN_06da1620
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// 0x06d8f840 / 0x06d8f970 -- ch2 0x3d REMOTEOBJECTCARGOUPDATE, { dword; byte; the
// equipment/cargo list }. Reaches FUN_06da2240 / FUN_06da2480 through the two helpers
// above, the same way retail's slots do.
// ===========================================================================
// ch2 0x3d FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE -- LAB_06d8f840 / LAB_06d8f970.
// Vtable 06db3c70 (ctor 06d9ecfd, header 0x2003d). Payload 0x0c.
//
// Carries the same equipment/cargo list as ch2 0x24 / 0x25 and ch3 0x16 / 0x17, through
// the same out-of-line bodies FUN_06da2240 / FUN_06da2480 (RPCPutEquipList /
// RPCGetEquipList in rpc_wire_generic.cpp).
//
// Wire order: m_ObjectID (payload+0x08), then the byte at payload+0x04 (one byte both ways;
// its padding never travels), then the list at payload+0x00.
// ===========================================================================
unsigned int CServerRemoteObjectCargoUpdatePacket::Encode(unsigned char** bufferHolder,
                                                                     unsigned int capacity,
                                                                     unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_ObjectID);                                       // / 06d8f8b8
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.PutByte(m_Flag);                                            // / 06d8f8f4
    if (stream.Failed()) {
        return stream.GetError();
    }
    if (!RPCPutEquipList(stream, &m_EquipHandle)) {                      // 06d8f902 FUN_06da2240
        return CRPCMarshalStream::ENCODE_OVERFLOW;
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerRemoteObjectCargoUpdatePacket::Decode(const unsigned char* buffer,
                                                                     unsigned int size,
                                                                     unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    unsigned int scratch = 0;
    if (!stream.GetDword(scratch)) {                                   // 06d8f9b7 / 06d8f9d6
        return stream.GetError();
    }
    m_ObjectID = scratch;
    unsigned char scratchByte = 0;
    if (!stream.GetByte(scratchByte)) {                                       // 06d8f9e5 / 06d8fa02
        return stream.GetError();
    }
    m_Flag = scratchByte;
    if (!RPCGetEquipList(stream, &m_EquipHandle)) {                      // 06d8fa17 FUN_06da2480
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}
