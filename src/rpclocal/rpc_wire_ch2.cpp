// Encode and Decode slots (vtable +0x04 and +0x08) of the large channel-2 packet types:
// CREATELOOT, SETREPUTATION, MISCOBJUPDATE, SENDCOMM, CREATEGUIDED, CREATEMINE, CREATECOUNTER,
// SETADDITEM, SETMISSIONOBJECTIVES and BURNFUSE, and the smaller types LAUNCH, SYSTEM_SWITCH_IN,
// SETGROUPFEELINGS, REQUESTSPACESCRIPT, REPLACEMISSIONOBJECTIVE, SET_CAMERA, LOADHINT,
// SETDIRECTIVE, PLAYERLIST, OBJECTCARGOUPDATE, SET_MUSIC and DAMAGEOBJECT.
//
// Retail: rpclocal.dll, the codec slots of the packet classes.

#include "rpc_containers.h"
#include "rpc_payloads.h"

// COMMON.DLL imports used here: [06db3108] Archetype::LargeIDToSmallID,
// [06db3000] Archetype::SmallIDToLargeID, [06db305c] SinglePlayer.
#include "common_goods.h"
#include "common_misc.h" // SinglePlayer
#include "rpc_packet_classes.h"

#include <cstdlib>
#include <cstring>
#include <new>

// Each packet class is identified by the routing header its constructor writes right
// after the vptr (162 such constructors, one per registry entry):
//   ch2 0x28 CREATELOOT      vtable 06db50ac = { dtor FUN_06d9d1d0, Encode LAB_06d928c0,
//                            Decode LAB_06d92d20, dump (IServerImpl::GetServerStats) }
//   ch2 0x29 SETREPUTATION   vtable 06db3d50 = { FUN_06d91eb0, LAB_06d91ed0, LAB_06d92350,
//                            FUN_06d92860 }
//   ch2 0x54 MISCOBJUPDATE   vtable 06db4018 = { FUN_06d98aa0, LAB_06d98d30, LAB_06d990d0,
//                            dump }
//
// Argument conventions:
//   * Encode (RET 0xc): arg1 is a pointer to the buffer pointer (dereferenced), arg2 the
//     capacity, arg3 receives the byte count including the two header bytes.
//   * Decode (RET 0xc): arg1 is the buffer pointer itself, arg2 the size, arg3 the
//     consumed count.
//   * FUN_06da1380 writes the two header bytes; FUN_06da13c0 (`XOR EAX,EAX ; RET 0xc`)
//     does nothing and is called at the end of an encoder and the start of a decoder.
//   * On failure retail returns the sticky error without touching the out-length.
//
// In single player packets are queued by pointer and neither slot is called.

// ===========================================================================
// ch2 0x28 FLPACKET_SERVER_CREATELOOT -- Encode LAB_06d928c0, Decode LAB_06d92d20
//
// Payload 0x14 (registry 0x34). The constructor stores a dword at +0x20, a byte at +0x24,
// the std::list allocator byte at +0x28 (garbage nobody reads), the dummy of a list with
// 0x50-byte nodes at +0x2c and the count at +0x30; the element is therefore 0x48 (the
// decoder's insert FUN_06d931f0 allocates the same 0x50).
//
// The wire element, in order:
//     +0x00  dword
//     +0x04  Archetype::LargeIDToSmallID -> word
//     +0x08  float (FLD/FSTP on encode, plain dword on decode)
//     +0x0c  word
//     +0x10  Archetype::LargeIDToSmallID -> word
//     +0x14  float
//     +0x18  dword
//     +0x1c  three dwords (FUN_06d8f510)
//   if (SinglePlayer()):
//     +0x28  three dwords (FUN_06d8f510)
//     +0x34  four dwords  (FUN_06d8f4f0)
//     +0x44  byte
//     +0x45  byte
//
// The single-player gate runs the other way round from CREATESHIP's (whose reputation tail
// is skipped in single player): here the two extra vectors travel only in single player.
// Both directions agree, so this is a per-site polarity, not PLAYER_TRADE's
// encoder/decoder inversion.
//
// FUN_06d8f510 / FUN_06d8f4f0 are three- and four-dword copies whose arguments swap between
// the directions.
// ===========================================================================

// ===========================================================================
// ch2 codec slots transcribed in rpc_wire_ch2.cpp -- see the file header there for
// how each packet class was tied to its channel/opcode through its constructor.
// ===========================================================================
unsigned int CServerCreateLootPacket::Encode(unsigned char** bufferHolder,
                                                        unsigned int capacity,
                                                        unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));   // FUN_06da1380
    stream.PutDword(m_Wire.ownerID);                          // payload+0x00
    stream.PutByte(m_Wire.kind);                           // payload+0x04

    // Only the low byte of the list's size travels; zero skips the loop.
    const unsigned char count = (unsigned char)(m_Wire.items.size & 0xffu);
    stream.PutByte(count);
    if (count != 0) {
        // 06d929bd dereferences the dummy node with no null check. A non-zero count
        // means PushBackLoot has built it.
        for (const RPCLootWireNode* node = m_Wire.items.head->next;
             node != m_Wire.items.head && !stream.Failed(); node = node->next) {
            const RPCLootWireRecord& record = node->value;
            stream.PutDword(record.lootID);
            stream.PutWord(Archetype::LargeIDToSmallID(record.contentsNickname));
            stream.PutDword(record.contentsHitPtsBits);                                   // FSTP
            stream.PutWord(record.units);
            stream.PutWord(Archetype::LargeIDToSmallID(record.containerNickname));
            stream.PutDword(record.hitPtsBits);                                   // FSTP
            stream.PutDword(record.nameOverride);
            stream.PutBytes(&record.posXBits, 12);
            if (SinglePlayer()) {                                                 // 06d92b7f / 06d92b87
                stream.PutBytes(&record.velXBits, 12);
                stream.PutBytes(&record.orientWBits, 16);
            }
            stream.PutByte(record.markedBy);
            stream.PutByte(record.temporary);
        }
    }
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    // The byte-statistics tail runs on the success path only.
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerCreateLootPacket::Decode(const unsigned char* buffer,
                                                        unsigned int size, unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // The dispatcher already consumed the two header bytes; the decoder's length excludes
    // them.

    unsigned int scratch = 0;
    if (!stream.GetDword(scratch)) {
        return stream.GetError();
    }
    m_Wire.ownerID = scratch;
    unsigned char small8 = 0;
    if (!stream.GetByte(small8)) {
        return stream.GetError();
    }
    m_Wire.kind = small8;
    unsigned char count = 0;
    if (!stream.GetByte(count)) {                              // 06d92dd7
        return stream.GetError();
    }
    // Zero elements skip the loop; it counts with a byte.
    for (unsigned int index = 0; index < (unsigned int)count; ++index) {
        // Retail zeroes a 0x48-byte stack record; FUN_06d931c0 writes the identity
        // quaternion (1, 0, 0, 0) at record+0x34, the only non-zero default.
        RPCLootWireRecord fresh;
        unsigned char* raw = reinterpret_cast<unsigned char*>(&fresh);
        for (unsigned int b = 0; b < (unsigned int)sizeof(RPCLootWireRecord); ++b) {
            raw[b] = 0;
        }
        fresh.orientWBits = 0x3f800000u;

        // FUN_06d931f0 == std::list::insert(end(), record): the element is linked first
        // and filled in place, so a short buffer leaves a partially decoded element.
        PushBackLoot(fresh);
        RPCLootWireList* list = &m_Wire.items;
        RPCLootWireRecord& record = list->head->prev->value;

        unsigned short smallValue = 0;
        if (!stream.GetDword(scratch)) { return stream.GetError(); }
        record.lootID = scratch;
        if (!stream.GetWord(smallValue)) { return stream.GetError(); }
        // Zero-extended, then converted.
        record.contentsNickname = Archetype::SmallIDToLargeID(smallValue);
        if (!stream.GetDword(scratch)) { return stream.GetError(); }
        record.contentsHitPtsBits = scratch;
        if (!stream.GetWord(smallValue)) { return stream.GetError(); }
        record.units = smallValue;
        if (!stream.GetWord(smallValue)) { return stream.GetError(); }
        record.containerNickname = Archetype::SmallIDToLargeID(smallValue);
        if (!stream.GetDword(scratch)) { return stream.GetError(); }
        record.hitPtsBits = scratch;
        if (!stream.GetDword(scratch)) { return stream.GetError(); }
        record.nameOverride = scratch;
        if (!stream.GetBytes(&record.posXBits, 12)) { return stream.GetError(); }// 06d92fe7
        if (SinglePlayer()) {                                                     // 06d92ff1 / 06d92ff9
            if (!stream.GetBytes(&record.velXBits, 12)) { return stream.GetError(); }
            if (!stream.GetBytes(&record.orientWBits, 16)) { return stream.GetError(); }
        }
        if (!stream.GetByte(small8)) { return stream.GetError(); }
        record.markedBy = small8;
        if (!stream.GetByte(small8)) { return stream.GetError(); }
        record.temporary = small8;
    }
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    // The byte-statistics tail runs on the success path only.
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x29 FLPACKET_SERVER_SETREPUTATION -- Encode LAB_06d91ed0, Decode LAB_06d92350
//
// Registry 0x68, payload 0x48. The ctor seeds payload+0x14..+0x24 with 1, 2, 4, 8, 0x10 --
// five bit flags -- and clears the byte at payload+0x34, the presence mask built from them.
// Both directions read the flag values out of the payload rather than using literals, and
// so does the port.
//
// ENCODE (LAB_06d91ed0) mutates the packet: payload+0x34 is an output.
//     mask = 0
//     if (affiliation != 0xffffffff) mask = flagAffiliation
//     if (SinglePlayer()) {
//         if (displayNameLength != 0)   mask |= flagDisplayName
//         if (*(int*)nameABuffer || *(int*)nameBBuffer)
//                                       mask |= flagNames
//         relCount = relations.m_Size
//         if (relCount != 0)
//             mask |= (relCount > 0xff) ? flagRelationsWord : flagRelationsByte    (signed compare)
//     }
//     PutByte(mask)
//     PutDword(vibeHandle)
//     if (mask & flagAffiliation) PutDword(affiliation)
//     if (mask & flagDisplayName) { PutByte((byte)displayNameLength)
//                         PutBytes(displayName, len * 2) }
//     if (mask & flagNames) { size+bytes of nameA
//                         size+bytes of nameB }
//     if (IsMPServer()) PutFloat(attitude)
//     else if (relCount != 0) {
//         (mask & flagRelationsWord) ? PutWord(count) : PutByte(count)
//         for each node: PutFloat(rel+0x04); PutDword(rel+0x00)
//     }
//
// DECODE (LAB_06d92350) is the inverse with three asymmetries, all reproduced:
//   1. The MP/relations fork asks a different function: the encoder IsMPServer(), the
//      decoder SinglePlayer() -- two different globals, not one predicate inverted.
//   2. The display-name length is written as a low byte but read back sign-extended, so
//      0x80..0xff decode negative.
//   3. The name buffer is allocated as len * 4 + 4 bytes while only len * 2 are copied,
//      terminated by a word at [buf + len*2].
// ===========================================================================

unsigned int CServerSetReputationPacket::Encode(unsigned char** bufferHolder,
                                                           unsigned int capacity,
                                                           unsigned int* outLength) {
    // Not const: the mask is written back into payload+0x34.

    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));   // FUN_06da1380

    const unsigned char flagAffiliation = (unsigned char)(m_Wire.maskAffiliation & 0xffu);
    const unsigned char flagNames = (unsigned char)(m_Wire.maskNames & 0xffu);
    const unsigned char flagDisplayName = (unsigned char)(m_Wire.maskDisplayName & 0xffu);
    const unsigned char flagRelationsByte = (unsigned char)(m_Wire.maskRelationsByte & 0xffu);
    const unsigned char flagRelationsWord = (unsigned char)(m_Wire.maskRelationsWord & 0xffu);

    unsigned char mask = 0;
    if (m_Wire.affiliation != kNoAffiliation) {                      // 06d91f14 CMP ...,-1
        mask = flagAffiliation;
    }
    unsigned int relCount = 0;
    if (SinglePlayer()) {                                      // 06d91f28 / 06d91f30
        if (m_Wire.displayNameLength != 0) {                     // 06d91f35
            mask = (unsigned char)(mask | flagDisplayName);
        }
        // Both buffers dereferenced untested; the marshaller always fills them.
        const unsigned int* nameAFirst = static_cast<const unsigned int*>(m_Wire.nameABuffer);
        const unsigned int* nameBFirst = static_cast<const unsigned int*>(m_Wire.nameBBuffer);
        if (*nameAFirst != 0 || *nameBFirst != 0) {
            mask = (unsigned char)(mask | flagNames);
        }
        relCount = m_Wire.relations.m_Size;
        if (relCount != 0) {                                   // 06d91f68
            // Retail compares signed on an unsigned count. Kept signed.
            if ((int)relCount > 0xff) {
                mask = (unsigned char)(mask | flagRelationsWord);
            } else {
                mask = (unsigned char)(mask | flagRelationsByte);
            }
        }
    }
    m_Wire.flags = mask;

    stream.PutByte(mask);
    stream.PutDword(m_Wire.vibeHandle);                          // payload+0x38
    if ((flagAffiliation & mask) != 0) {                                 // 06d91fef
        stream.PutDword(m_Wire.affiliation);
    }
    if ((flagDisplayName & mask) != 0) {                                 // 06d92028
        stream.PutByte((unsigned char)(m_Wire.displayNameLength & 0xffu));
        stream.PutBytes(m_Wire.displayName, m_Wire.displayNameLength * 2u);
    }
    if ((flagNames & mask) != 0) {                                 // 06d920b4
        RPCPutSizedBlock(stream, m_Wire.nameASize, m_Wire.nameABuffer);
        RPCPutSizedBlock(stream, m_Wire.nameBSize, m_Wire.nameBBuffer);
    }
    if (IsMPServer()) {                                        // 06d921d0 / 06d921d8
        stream.PutFloat(m_Wire.attitude);                        // FLD/FSTP
    } else if (relCount != 0) {                                // 06d92216
        if ((flagRelationsWord & mask) != 0) {                            // 06d92227
            stream.PutWord((unsigned short)(relCount & 0xffffu));
        } else {
            stream.PutByte((unsigned char)(relCount & 0xffu));
        }
        // The dummy is dereferenced untested; a non-zero count means it was built.
        for (const RPCRelationNode* node = m_Wire.relations.m_Head->next;
             node != m_Wire.relations.m_Head && !stream.Failed(); node = node->next) {
            // The value is used untested; the pair travels second field first.
            const RPCRelation* relation = node->value;
            stream.PutDword(relation->feelingBits);
            stream.PutDword(relation->groupID);
        }
    }
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    // The byte-statistics tail runs on the success path only.
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerSetReputationPacket::Decode(const unsigned char* buffer,
                                                           unsigned int size,
                                                           unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);

    const unsigned char flagAffiliation = (unsigned char)(m_Wire.maskAffiliation & 0xffu);
    const unsigned char flagNames = (unsigned char)(m_Wire.maskNames & 0xffu);
    const unsigned char flagDisplayName = (unsigned char)(m_Wire.maskDisplayName & 0xffu);
    const unsigned char flagRelationsByte = (unsigned char)(m_Wire.maskRelationsByte & 0xffu);
    const unsigned char flagRelationsWord = (unsigned char)(m_Wire.maskRelationsWord & 0xffu);

    unsigned char mask = 0;
    if (!stream.GetByte(mask)) {                               // 06d923bd
        return stream.GetError();
    }
    m_Wire.flags = mask;
    unsigned int scratch = 0;
    if (!stream.GetDword(scratch)) {
        return stream.GetError();
    }
    m_Wire.vibeHandle = scratch;
    if ((flagAffiliation & mask) != 0) {                                 // 06d923ef
        if (!stream.GetDword(scratch)) {
            return stream.GetError();
        }
        m_Wire.affiliation = scratch;
    } else {
        m_Wire.affiliation = kNoAffiliation;
    }

    if (SinglePlayer()) {                                      // 06d9242a / 06d92432
        if ((flagDisplayName & mask) != 0) {                             // 06d9243b
            unsigned char raw = 0;
            if (!stream.GetByte(raw)) {                        // 06d92466
                return stream.GetError();
            }
            // Sign-extended into the dword length.
            const int signedValue = (int)(signed char)raw;
            m_Wire.displayNameLength = (unsigned int)signedValue;
            // Retail quirk: a negative length is not refused; it reaches operator new and
            // the cursor check wrapped.
            const unsigned int chars = (unsigned int)signedValue;
            // Four bytes per character plus four, for a buffer used two bytes per
            // character. Bare new in retail.
            void* block = ::operator new(chars * 4u + 4u, std::nothrow);
            m_Wire.displayName = static_cast<wchar_t*>(block);
            if (!stream.GetBytes(block, chars * 2u)) {
                return stream.GetError();
            }
            static_cast<unsigned short*>(block)[chars] = 0;
        } else {
            m_Wire.displayNameLength = 0;
        }
        if ((flagNames & mask) != 0) {                             // 06d924e9
            // FUN_06da1620 on payload+0x00 and payload+0x08, each a {size, buffer} pair.
            if (!RPCGetSizedBlock(stream, m_Wire.nameASize, m_Wire.nameABuffer)) {
                return stream.GetError();
            }
            if (!RPCGetSizedBlock(stream, m_Wire.nameBSize, m_Wire.nameBBuffer)) {
                return stream.GetError();
            }
        }
    }

    // SinglePlayer() again: the fork the encoder makes on IsMPServer() instead.
    if (SinglePlayer()) {
        const unsigned char present = (unsigned char)(flagRelationsByte | flagRelationsWord);      // OR
        if ((mask & present) != 0) {                                        // 06d9251e
            unsigned int count = 0;
            if ((mask & flagRelationsWord) != 0) {                                     // 06d92528
                unsigned short wide = 0;
                if (!stream.GetWord(wide)) {                                // 06d9254f
                    return stream.GetError();
                }
                count = wide;                                               // zero-extended
            } else {
                unsigned char narrow = 0;
                if (!stream.GetByte(narrow)) {                              // 06d92581
                    return stream.GetError();
                }
                count = narrow;                                             // MOVZX
            }
            for (unsigned int index = 0; index < count; ++index) {
                // Retail quirk: operator new(8) before the two reads; a failed bounds check
                // leaks the element.
                RPCRelation* relation = static_cast<RPCRelation*>(
                    ::operator new(sizeof(RPCRelation), std::nothrow));
                if (!stream.GetDword(scratch)) {
                    return stream.GetError();
                }
                relation->feelingBits = scratch;
                if (!stream.GetDword(scratch)) {
                    return stream.GetError();
                }
                relation->groupID = scratch;
                // operator new(0xc) node; bumps the list size.
                m_Wire.relations.Link(relation);
            }
        }
    } else {
        if (!stream.GetFloat(m_Wire.attitude)) {                              // 06d92689
            return stream.GetError();                                       // LAB_06d92668
        }
    }
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    // The byte-statistics tail runs on the success path only.
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x54 FLPACKET_SERVER_MISCOBJUPDATE -- Encode LAB_06d98d30, Decode LAB_06d990d0
//
// Registry 0x6c, payload 0x4c: a 16-bit presence mask and nine optional members. The codec
// confirms payload+0x20 is a wide basic_string (count doubled, _Nullstr fallback
// [06db3190], decoder measures with wcslen) and payload+0x48 is the m_IDs count.
//
// Field order, identical in both directions, with the gating mask bit:
//     ---     word   the mask itself
//     0x0008  dword  payload+0x08
//     0x0004  dword  payload+0x04
//     0x0001  dword  payload+0x14
//     0x0002  dword  payload+0x18 then dword +0x1c
//     0x0010  word   character count, then count*2 bytes
//     0x0020  dword  payload+0x34
//     0x0040  word   payload+0x0c
//     0x0080  dword  payload+0x10
//     0x0100  byte   the m_IDs count, then that many dwords
//
// Bit 0x0080 is tested as the sign bit of the mask's low byte, and bit 0x0100 in the high
// byte; both are the same bits.
//
// The decoder takes the stored string length from wcslen of its terminated scratch copy,
// not from the wire count, so an embedded NUL truncates the string. Reproduced.
// ===========================================================================


unsigned int CServerMiscObjUpdatePacket::Encode(unsigned char** bufferHolder,
                                                           unsigned int capacity,
                                                           unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));   // FUN_06da1380
    const unsigned short flags = m_Wire.m_Flags;
    stream.PutWord(flags);
    if ((flags & MISC_OBJ_UPDATE_FLAG_OBJECT_ID) != 0) {         // 06d98daf TEST ...,0x8
        stream.PutDword(m_Wire.m_ObjectID);
    }
    if ((flags & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0) {         // 06d98de4
        stream.PutDword(m_Wire.m_PlayerID);
    }
    if ((flags & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0) {         // 06d98e19
        stream.PutDword(m_Wire.m_GroupID);
    }
    if ((flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0) {               // 06d98e4e
        stream.PutDword(m_Wire.m_MissionID);
        stream.PutDword(m_Wire.m_MissionSetBy);
    }
    if ((flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0) {               // 06d98eb2
        // Only the low word of the character count travels, and the same word doubled is
        // the byte run.
        const unsigned short chars = (unsigned short)(m_Wire.m_Text.size() & 0xffffu);
        stream.PutWord(chars);
        // Retail's buffer pointer, or _Nullstr when never allocated: c_str().
        stream.PutBytes(m_Wire.m_Text.c_str(), (unsigned int)chars * 2u);
    }
    if ((flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0) {         // 06d98f45
        stream.PutDword(m_Wire.m_Affiliation);
    }
    if ((flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0) {         // 06d98f7c
        stream.PutWord(m_Wire.m_Rank);
    }
    if ((flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0) {         // 06d98fb5 TEST AL,AL / JNS
        stream.PutDword(m_Wire.m_SystemID);
    }
    if ((flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0) {                // 06d98fed TEST [+0x21],1
        stream.PutByte(m_Wire.m_IDCount);
        // Walks Begin..End and ships every element whether or not the count byte agrees.
        for (std::vector<unsigned int>::const_iterator id = m_Wire.m_IDs.begin();
             id != m_Wire.m_IDs.end() && !stream.Failed(); ++id) {
            stream.PutDword(*id);
        }
    }
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    // The byte-statistics tail runs on the success path only.
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerMiscObjUpdatePacket::Decode(const unsigned char* buffer,
                                                           unsigned int size,
                                                           unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);

    unsigned short flags = 0;
    if (!stream.GetWord(flags)) {                              // 06d9913f
        return stream.GetError();
    }
    m_Wire.m_Flags = flags;
    unsigned int scratch = 0;
    if ((flags & MISC_OBJ_UPDATE_FLAG_OBJECT_ID) != 0) {         // 06d99149 TEST AL,0x8
        if (!stream.GetDword(scratch)) { return stream.GetError(); }
        m_Wire.m_ObjectID = scratch;
    }
    if ((flags & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0) {         // 06d9917b
        if (!stream.GetDword(scratch)) { return stream.GetError(); }
        m_Wire.m_PlayerID = scratch;
    }
    if ((flags & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0) {         // 06d991ab
        if (!stream.GetDword(scratch)) { return stream.GetError(); }
        m_Wire.m_GroupID = scratch;
    }
    if ((flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0) {               // 06d991db
        if (!stream.GetDword(scratch)) { return stream.GetError(); }
        m_Wire.m_MissionID = scratch;
        if (!stream.GetDword(scratch)) { return stream.GetError(); }
        m_Wire.m_MissionSetBy = scratch;
    }
    if ((flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0) {               // 06d99235
        unsigned short wireChars = 0;
        if (!stream.GetWord(wireChars)) {                      // 06d9925f
            return stream.GetError();
        }
        // Bare MSVCRT malloc of count*2 + 2. Retail quirk: a failed bounds check leaks the
        // scratch buffer; only the success path frees it.
        const unsigned int bytes = (unsigned int)wireChars * 2u;
        wchar_t* textScratch = static_cast<wchar_t*>(malloc(bytes + 2u));
        if (!stream.GetBytes(textScratch, bytes)) {                   // 06d992b3
            return stream.GetError();
        }
        textScratch[wireChars] = 0;
        // The stored length comes from the terminator (wcslen), not the wire count.
        unsigned int chars = 0;
        while (textScratch[chars] != 0) {
            ++chars;
        }
        // Inlined basic_string::assign(textScratch, chars).
        m_Wire.m_Text.assign(textScratch, (size_t)chars);
        free(textScratch);
    }
    if ((flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0) {         // 06d9932e
        if (!stream.GetDword(scratch)) { return stream.GetError(); }
        m_Wire.m_Affiliation = scratch;
    }
    if ((flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0) {         // 06d99362
        unsigned short word = 0;
        if (!stream.GetWord(word)) { return stream.GetError(); }
        m_Wire.m_Rank = word;
    }
    if ((flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0) {         // 06d99398 TEST AL,AL / JNS
        if (!stream.GetDword(scratch)) { return stream.GetError(); }
        m_Wire.m_SystemID = scratch;
    }
    if ((flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0) {                // 06d993cd TEST [+0x21],1
        unsigned char count = 0;
        if (!stream.GetByte(count)) {                          // 06d993f8
            return stream.GetError();
        }
        m_Wire.m_IDCount = count;
        for (unsigned int index = 0; index < (unsigned int)count; ++index) {
            if (!stream.GetDword(scratch)) {                   // 06d9943a
                return stream.GetError();
            }
            // Inlined vector::insert(End, 1, value).
            m_Wire.m_IDs.push_back(scratch);
        }
    }
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    // The byte-statistics tail runs on the success path only.
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x4f FLPACKET_SERVER_SENDCOMM -- Encode LAB_06dad000, Decode LAB_06dad320
//
// Constructor FUN_06d9eab0, routing header 0x2004f, vtable 06db52dc = { dtor FUN_06d9eaf0,
// Encode LAB_06dad000, Decode LAB_06dad320, dump }. The constructor defaults the
// discriminator at payload+0x54 to 1 and zeroes the id count (+0x3c) and the buffer pointer
// (+0x44), which makes the decoder's free-then-allocate safe on a fresh packet.
//
// Registry 0x78, payload 0x58. The codec agrees field for field with the layout read from
// the sender and receiver (RPCCostume):
//
//     commCostume.head        payload+0x0c   dword on the wire
//     commCostume.body        payload+0x10   dword on the wire
//     commCostume.leftHand    payload+0x14   never travels
//     commCostume.rightHand   payload+0x18   never travels
//     commCostume.ids[0..7]   payload+0x1c   dwords, count of them
//     commCostume.count       payload+0x3c   low byte on the wire
//
// payload+0x54 is unused by the delivery path but on the wire it gates the whole id block:
// when it is zero the encoder skips payload+0x0c..+0x3c and the decoder clears them.
//
// Wire order:
//     payload+0x00  dword
//     payload+0x04  dword
//     payload+0x08  dword
//     payload+0x54  byte, the discriminator
//   if (payload+0x54 != 0): the id block, as above
//     payload+0x40  dword
//     payload+0x48  byte, textCount
//     payload+0x44  textCount dwords through a pointer
//     payload+0x4c  dword, only its low word travels
//     payload+0x50  float, quantised to one byte
//
// Easy to get backwards:
//  1. commCostume.count is a dword tested signed, but only its low byte travels and it comes back
//     zero-extended. textCount is a byte read back sign-extended everywhere. Two
//     extensions in one packet.
//  2. The decoder owns the buffer: it frees any pointer already at payload+0x44, then
//     allocates textCount * 4. ~CServerSendCommPacket is the matching teardown.
//  3. payload+0x50 is quantised in two stages (x 0.1f, x 255.0, ftol) and decoded with the
//     single constant 1/25.5 after zero-extension: it covers [0,10] unsigned -- the
//     opposite of the orientation bytes in rpc_wire_ch1.cpp.
//
// Single player never calls either slot; the packet is queued by pointer.
// ===========================================================================

// payload+0x50 is declared as raw bits (the delivery path moves it as a stack dword); the
// codec needs a float, so the bytes are copied rather than type-punned.
static void RPCSendCommMoveFloatBits(void* dest, const void* source) {
    unsigned char* out = static_cast<unsigned char*>(dest);
    const unsigned char* in = static_cast<const unsigned char*>(source);
    for (unsigned int i = 0; i < 4u; ++i) {
        out[i] = in[i];
    }
}

// Retail quirk: the inline array is eight entries wide but both ids loops are bounded by
// the count alone, re-read from payload+0x3c every pass and compared signed. A count above
// eight walks off the end of ids (ids[8] is the count); the port does the same.

unsigned int CServerSendCommPacket::Encode(unsigned char** bufferHolder,
                                                      unsigned int capacity,
                                                      unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));   // FUN_06da1380

    stream.PutDword(m_Wire.senderID);
    stream.PutDword(m_Wire.receiverID);
    stream.PutDword(m_Wire.voiceID);
    stream.PutByte(m_Wire.receiverIsOwnShip);
    if (m_Wire.receiverIsOwnShip != 0) {                                // 06dad0ea / 06dad0ef JZ
        stream.PutDword(m_Wire.commCostume.head);
        stream.PutDword(m_Wire.commCostume.body);
        // The low byte of the dword count travels; the loop bound is the whole dword,
        // signed.
        stream.PutByte((unsigned char)((unsigned int)m_Wire.commCostume.count & 0xffu));
        const unsigned int* const idSlots = m_Wire.commCostume.ids;
        for (int index = 0; index < m_Wire.commCostume.count && !stream.Failed(); ++index) {
            stream.PutDword(idSlots[index]);
        }
    }
    stream.PutDword(m_Wire.captionIDs);
    stream.PutByte(m_Wire.textCount);
    // The loop bound is the byte, signed.
    const int signedBufferCount = (int)(signed char)m_Wire.textCount;
    if (signedBufferCount > 0) {
        // payload+0x44 dereferenced untested.
        for (int index = 0; index < signedBufferCount && !stream.Failed(); ++index) {
            stream.PutDword(m_Wire.textIDs[index]);
        }
    }
    // The dword's low half only.
    stream.PutWord((unsigned short)(m_Wire.permutationIDs & 0xffffu));
    float scaled = 0.0f;
    RPCSendCommMoveFloatBits(&scaled, &m_Wire.durationBits);
    stream.PutQuantizedTwoStage(scaled, CRPCMarshalStream::TENTH_SCALE,
                                CRPCMarshalStream::PERCENT_SCALE);

    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerSendCommPacket::Decode(const unsigned char* buffer,
                                                      unsigned int size, unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }

    unsigned int scratch = 0;
    unsigned short small16 = 0;
    unsigned char small8 = 0;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.senderID = scratch;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.receiverID = scratch;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.voiceID = scratch;
    if (!stream.GetByte(small8)) { return stream.GetError(); }
    m_Wire.receiverIsOwnShip = small8;
    if (small8 != 0) {                                         // 06dad40d JZ
        if (!stream.GetDword(scratch)) { return stream.GetError(); }
        m_Wire.commCostume.head = scratch;
        if (!stream.GetDword(scratch)) { return stream.GetError(); }
        m_Wire.commCostume.body = scratch;
        // Not on the wire; the decoder clears them.
        m_Wire.commCostume.leftHand = 0;
        m_Wire.commCostume.rightHand = 0;
        if (!stream.GetByte(small8)) { return stream.GetError(); }
        // Zero-extended into the dword.
        m_Wire.commCostume.count = (int)(unsigned int)small8;
        unsigned int* const idSlots = m_Wire.commCostume.ids;
        for (int index = 0; index < m_Wire.commCostume.count; ++index) {
            if (!stream.GetDword(scratch)) { return stream.GetError(); }
            idSlots[index] = scratch;
        }
    } else {
        // LAB_06dad4dd clears the whole id block except its ids array.
        m_Wire.commCostume.head = 0;
        m_Wire.commCostume.body = 0;
        m_Wire.commCostume.leftHand = 0;
        m_Wire.commCostume.rightHand = 0;
        m_Wire.commCostume.count = 0;
    }
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.captionIDs = scratch;
    if (!stream.GetByte(small8)) { return stream.GetError(); }
    m_Wire.textCount = small8;

    // The old pointer is freed first, so a packet decoded twice does not leak.
    if (m_Wire.textIDs != nullptr) {
        ::operator delete(m_Wire.textIDs);
        m_Wire.textIDs = nullptr;
    }
    const int signedBufferCount = (int)(signed char)m_Wire.textCount;
    // Retail quirk: bare operator new(count << 2) with no sign test, so 0x80..0xff reach it
    // as a negative count shifted left; zero allocates zero bytes. Only the loop is gated.
    m_Wire.textIDs = static_cast<unsigned int*>(
        ::operator new((unsigned int)signedBufferCount << 2, std::nothrow));
    if (signedBufferCount > 0) {
        for (int index = 0; index < signedBufferCount; ++index) {
            if (!stream.GetDword(scratch)) { return stream.GetError(); }
            m_Wire.textIDs[index] = scratch;
        }
    }
    if (!stream.GetWord(small16)) { return stream.GetError(); }
    // Zero-extended into the dword.
    m_Wire.permutationIDs = (unsigned int)small16;
    float scaled = 0.0f;
    if (!stream.GetQuantizedUnsigned(scaled, CRPCMarshalStream::TENTH_INV_SCALE)) {
        return stream.GetError();
    }
    RPCSendCommMoveFloatBits(&m_Wire.durationBits, &scaled);

    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// The orientation fields below are declared as raw dwords (the payload marshallers copy
// argument dwords into them) while the codec does FLD / FMUL / ftol on them; these two
// convert. rpc_containers.cpp has its own static pair.
// ===========================================================================
static float RPCCreateBitsToFloat(unsigned int bits) {
    float value = 0.0f;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static unsigned int RPCCreateFloatToBits(float value) {
    unsigned int bits = 0;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

// ===========================================================================
// ch2 0x37 FLPACKET_SERVER_CREATEGUIDED -- Encode LAB_06da84e0, Decode FUN_06da8810
//
// Constructor FUN_06d9c9a0, routing header 0x20037, vtable 06db500c = { dtor FUN_06d9af50,
// Encode LAB_06da84e0, Decode FUN_06da8810, the shared dump body }. Registry 0x58, payload
// 0x38.
//
// The constructor seeds 1.0f at payload+0x28 and zeroes the next three dwords: W first in
// memory, but the codec sends X, Y, Z and W last.
//
// payload+0x00 never crosses the wire: the decoder writes a literal zero there first.
//
// Encode field order:
//     PutWord(LargeIDToSmallID(payload+0x04))
//     PutDword(payload+0x08)
//     PutWord (payload+0x0c)
//     PutDword(payload+0x10)
//     PutWord (payload+0x14)
//     PutDword(payload+0x18)
//     PutBytes(payload+0x1c, 12)                FUN_06d8f510
//     four quantized bytes, scale 127.0 out and 1/127 back, sign-extended on decode
//
// The encoder computes its four ftol results into stack slots (two of them its own spent
// argument slots) long before writing them; reading those stores as consecutive locals
// would permute the quadruple.
// ===========================================================================

unsigned int CServerCreateGuidedPacket::Encode(unsigned char** bufferHolder,
                                                          unsigned int capacity,
                                                          unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));   // FUN_06da1380
    stream.PutWord(Archetype::LargeIDToSmallID(m_Wire.archetypeNickname));     // / 06da8564
    stream.PutDword(m_Wire.ownerID);
    stream.PutWord(m_Wire.subObjID);
    stream.PutDword(m_Wire.targetID);
    stream.PutWord(m_Wire.targetSubObjID);
    stream.PutDword(m_Wire.objID);
    stream.PutBytes(&m_Wire.posXBits, 12);
    stream.PutQuantized(RPCCreateBitsToFloat(m_Wire.orientXBits),
                        CRPCMarshalStream::ORIENTATION_SCALE);        // > 06da8709
    stream.PutQuantized(RPCCreateBitsToFloat(m_Wire.orientYBits),
                        CRPCMarshalStream::ORIENTATION_SCALE);        // > 06da8738
    stream.PutQuantized(RPCCreateBitsToFloat(m_Wire.orientZBits),
                        CRPCMarshalStream::ORIENTATION_SCALE);        // > 06da8767
    stream.PutQuantized(RPCCreateBitsToFloat(m_Wire.orientWBits),
                        CRPCMarshalStream::ORIENTATION_SCALE);        // > 06da8792

    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerCreateGuidedPacket::Decode(const unsigned char* buffer,
                                                          unsigned int size,
                                                          unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);

    m_Wire.ownerPlayer = 0;
    unsigned short small16 = 0;
    unsigned int scratch = 0;
    if (!stream.GetWord(small16)) { return stream.GetError(); }
    // Zero-extended before the call.
    m_Wire.archetypeNickname = Archetype::SmallIDToLargeID(small16);
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.ownerID = scratch;
    if (!stream.GetWord(small16)) { return stream.GetError(); }
    m_Wire.subObjID = small16;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.targetID = scratch;
    if (!stream.GetWord(small16)) { return stream.GetError(); }
    m_Wire.targetSubObjID = small16;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.objID = scratch;
    if (!stream.GetBytes(&m_Wire.posXBits, 12)) {                     // 06da8983 FUN_06d8f510
        return stream.GetError();
    }

    // In the order the encoder wrote them: X, Y, Z, then W at +0x28.
    float quantized = 0.0f;
    if (!stream.GetQuantizedSigned(quantized, CRPCMarshalStream::ORIENTATION_INV_SCALE)) {
        return stream.GetError();
    }
    m_Wire.orientXBits = RPCCreateFloatToBits(quantized);
    if (!stream.GetQuantizedSigned(quantized, CRPCMarshalStream::ORIENTATION_INV_SCALE)) {
        return stream.GetError();
    }
    m_Wire.orientYBits = RPCCreateFloatToBits(quantized);
    if (!stream.GetQuantizedSigned(quantized, CRPCMarshalStream::ORIENTATION_INV_SCALE)) {
        return stream.GetError();
    }
    m_Wire.orientZBits = RPCCreateFloatToBits(quantized);
    if (!stream.GetQuantizedSigned(quantized, CRPCMarshalStream::ORIENTATION_INV_SCALE)) {
        return stream.GetError();
    }
    m_Wire.orientWBits = RPCCreateFloatToBits(quantized);

    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x2c FLPACKET_SERVER_CREATEMINE   -- Encode LAB_06da95d0, Decode LAB_06da98d0
// ch2 0x2d FLPACKET_SERVER_CREATECOUNTER -- Encode LAB_06da9b50, Decode LAB_06da9e40
//
// Same registry size (0x68, payload 0x48) but different codecs:
//   * CREATEMINE translates its archetype (LargeIDToSmallID / SmallIDToLargeID);
//     CREATECOUNTER calls no COMMON.DLL import at all.
//   * CREATEMINE puts most of its payload behind `if (SinglePlayer())`; CREATECOUNTER has
//     no conditional.
//   * The constructors seed the unit quaternion one field apart: CREATEMINE's word at
//     payload+0x0c is zero, CREATECOUNTER carries an extra dword at +0x0c and its word at
//     +0x10 is seeded from COMMON.DLL SUBOBJ_ID_NONE.
//
// CREATEMINE: constructor FUN_06d9ce00, vtable 06db506c, header 0x2002c. CREATECOUNTER:
// constructor FUN_06d9cea0, vtable 06db507c, header 0x2002d.
//
// CREATEMINE's payload+0x44 does not cross the wire; the decoder zeroes it on both paths.
//
// Neither codec quantizes anything: position and orientation move through FUN_06d8f510
// (three dwords) and FUN_06d8f4f0 (four dwords) as raw bytes.
// ===========================================================================

unsigned int CServerCreateMinePacket::Encode(unsigned char** bufferHolder,
                                                        unsigned int capacity,
                                                        unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));   // FUN_06da1380
    stream.PutDword(m_Wire.objID);
    stream.PutWord(Archetype::LargeIDToSmallID(m_Wire.archetypeNickname));     // / 06da9689
    stream.PutDword(m_Wire.ownerID);
    stream.PutWord(m_Wire.subObjID);
    // payload+0x20..+0x2b -- not payload+0x10, which travels later and only in SP.
    stream.PutBytes(&m_Wire.posXBits, 12);
    if (SinglePlayer()) {                                             // 06da9745 / 06da974d
        stream.PutBytes(&m_Wire.orientWBits, 16);                        // FUN_06d8f4f0
        stream.PutBytes(&m_Wire.velXBits, 12);                        // FUN_06d8f510
        stream.PutBytes(&m_Wire.angVelXBits, 12);                        // FUN_06d8f510
    }

    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerCreateMinePacket::Decode(const unsigned char* buffer,
                                                        unsigned int size, unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // 06da98fc FUN_06da13c0 -- consumes nothing.

    unsigned int scratch = 0;
    unsigned short small16 = 0;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.objID = scratch;
    if (!stream.GetWord(small16)) { return stream.GetError(); }
    m_Wire.archetypeNickname = Archetype::SmallIDToLargeID(small16);           // / 06da9974
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.ownerID = scratch;
    if (!stream.GetWord(small16)) { return stream.GetError(); }
    m_Wire.subObjID = small16;
    if (!stream.GetBytes(&m_Wire.posXBits, 12)) {                     // 06da99f4
        return stream.GetError();
    }
    if (SinglePlayer()) {                                             // 06da99fe / 06da9a06
        if (!stream.GetBytes(&m_Wire.orientWBits, 16)) {                 // 06da9a34
            return stream.GetError();
        }
        if (!stream.GetBytes(&m_Wire.velXBits, 12)) {                 // 06da9a66
            return stream.GetError();
        }
        if (!stream.GetBytes(&m_Wire.angVelXBits, 12)) {                 // 06da9a98
            return stream.GetError();
        }
    }
    m_Wire.ownerPlayer = 0;

    // 06da9ab2 FUN_06da13c0 -- consumes nothing.
    if (stream.Failed()) {
        return stream.GetError();                                     // LAB_06da9b14
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerCreateCounterPacket::Encode(unsigned char** bufferHolder,
                                                           unsigned int capacity,
                                                           unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));   // FUN_06da1380
    stream.PutDword(m_Wire.archetypeNickname);
    stream.PutDword(m_Wire.objID);
    stream.PutDword(m_Wire.ownerPlayer);
    stream.PutDword(m_Wire.ownerID);
    stream.PutWord(m_Wire.subObjID);
    stream.PutBytes(&m_Wire.orientWBits, 16);                            // FUN_06d8f4f0
    stream.PutBytes(&m_Wire.posXBits, 12);                            // FUN_06d8f510
    stream.PutBytes(&m_Wire.velXBits, 12);                            // FUN_06d8f510
    stream.PutBytes(&m_Wire.angVelXBits, 12);                            // FUN_06d8f510

    // 06da9dce FUN_06da13c0 -- emits nothing.
    if (stream.Failed()) {
        return stream.GetError();                                     // LAB_06da9e28
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerCreateCounterPacket::Decode(const unsigned char* buffer,
                                                           unsigned int size,
                                                           unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // 06da9e6c FUN_06da13c0 -- consumes nothing.

    unsigned int scratch = 0;
    unsigned short small16 = 0;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.archetypeNickname = scratch;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.objID = scratch;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.ownerPlayer = scratch;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.ownerID = scratch;
    if (!stream.GetWord(small16)) { return stream.GetError(); }
    m_Wire.subObjID = small16;
    if (!stream.GetBytes(&m_Wire.orientWBits, 16)) {                     // 06da9f81
        return stream.GetError();
    }
    if (!stream.GetBytes(&m_Wire.posXBits, 12)) {                     // 06da9fb3
        return stream.GetError();
    }
    if (!stream.GetBytes(&m_Wire.velXBits, 12)) {                     // 06da9fe5
        return stream.GetError();
    }
    if (!stream.GetBytes(&m_Wire.angVelXBits, 12)) {                     // 06daa013
        return stream.GetError();
    }

    // 06daa026 FUN_06da13c0 -- consumes nothing.
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());         // onwards
    return 0;
}

// ===========================================================================
// ch2 0x2e FLPACKET_SERVER_SETADDITEM -- Encode LAB_06d96f90, Decode LAB_06d97210
//
// Constructor FUN_06d9c440, vtable 06db3ee4, header 0x2002e. Registry 0x40, payload 0x20
// (the ctor's byte store to payload+0x19 confirms mission's width).
//
// Wire order, neither struct nor argument order; the decoder is the strict inverse:
//     PutDword(archID)          payload+0x00
//     PutDword(id)              payload+0x10
//     PutDword(count)           payload+0x04
//     PutFloat(health)          payload+0x14   raw bytes, not quantized
//     PutByte (equipped)       payload+0x18
//     PutByte (mission)        payload+0x19
//     PutDword(addResult)       payload+0x0c
//     PutDword(hardpointSize)   payload+0x08   strlen + 1
//     the hardpoint bytes, only when hardpointSize != 0
//
// Retail quirks reproduced:
//   * the decoder allocates before the bounds check, so a truncated packet leaves the
//     block for the packet's destructor (as FUN_06da1620);
//   * it does not free a previous hardpoint first (SENDCOMM's decoder does), so a packet
//     decoded twice leaks the first buffer (docs/re/packet_format_quirks.md).
// ===========================================================================

unsigned int CServerSetAddItemPacket::Encode(unsigned char** bufferHolder,
                                                        unsigned int capacity,
                                                        unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));   // FUN_06da1380
    stream.PutDword(m_Wire.archID);
    stream.PutDword(m_Wire.id);
    stream.PutDword((unsigned int)m_Wire.count);
    stream.PutFloat(m_Wire.health);
    stream.PutByte(m_Wire.equipped);
    stream.PutByte(m_Wire.mission);
    stream.PutDword(m_Wire.addResult);
    stream.PutDword(m_Wire.hardpointSize);
    if (m_Wire.hardpointSize != 0) {                                    // 06d9714f / 06d97154
        stream.PutBytes(m_Wire.hardpoint, m_Wire.hardpointSize);
    }

    // 06d971ad FUN_06da13c0 -- emits nothing.
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerSetAddItemPacket::Decode(const unsigned char* buffer,
                                                        unsigned int size, unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // 06d9723a FUN_06da13c0 -- consumes nothing.

    unsigned int scratch = 0;
    unsigned char small8 = 0;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.archID = scratch;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.id = scratch;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.count = (int)scratch;
    if (!stream.GetFloat(m_Wire.health)) { return stream.GetError(); }  // 06d972f6
    if (!stream.GetByte(small8)) { return stream.GetError(); }
    m_Wire.equipped = small8;
    if (!stream.GetByte(small8)) { return stream.GetError(); }
    m_Wire.mission = small8;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.addResult = scratch;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.hardpointSize = scratch;
    if (m_Wire.hardpointSize != 0) {                                    // 06d97390 / 06d97395
        // Allocated before the bounds check, exactly as retail does; the pointer is
        // stored whether or not the copy then fits.
        char* block = static_cast<char*>(
            ::operator new(m_Wire.hardpointSize, std::nothrow));        // bare
        m_Wire.hardpoint = block;
        if (!stream.GetBytes(m_Wire.hardpoint, m_Wire.hardpointSize)) {   // 06d973c7..06d973e1
            return stream.GetError();
        }
    }

    // 06d973f8 FUN_06da13c0 -- consumes nothing.
    if (stream.Failed()) {
        return stream.GetError();                                     // LAB_06d9745a
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());         // onwards
    return 0;
}

// ===========================================================================
// ch2 0x35 FLPACKET_SERVER_SETMISSIONOBJECTIVES -- Encode LAB_06d8fc90,
//                                                  Decode FUN_06d8ffd0
//
// Constructor FUN_06d9da40, vtable 06db3c90, header 0x20035. Registry 0x48, payload 0x28.
// The constructor builds the objective list's dummy itself (0xc-byte nodes, header at
// payload+0x1c = {allocator byte, m_Head, m_Size}); the allocator byte is copied from an
// uninitialised temporary and is not a field.
//
// Encode order, not struct order:
//     PutDword(payload+0x00)
//     PutDword(payload+0x18)  the count, ahead of everything it counts
//     PutDword(payload+0x04)
//     {dword size, bytes} payload+0x08/+0x0c
//     {dword size, bytes} payload+0x10/+0x14
//     per node: PutByte(record+0x00)
//               {dword size, bytes} record+0x04/+0x08
//
// The list walk is guarded twice (count == 0, list empty); both guards are reproduced.
//
// Decode (FUN_06d8ffd0): RPCGetSizedBlock (FUN_06da1620) three times; each record is
// operator new(0xc) with +0x04/+0x08 zeroed and byte 0 from the wire, pushed before the
// sentinel. Only the list's own m_Size is bumped; the payload count comes off the wire.
// ===========================================================================

unsigned int CServerSetMissionObjectivesPacket::Encode(unsigned char** bufferHolder,
                                                                  unsigned int capacity,
                                                                  unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));   // FUN_06da1380
    stream.PutDword(m_Wire.missionID);
    stream.PutDword(m_Wire.count);
    stream.PutDword(m_Wire.missionType);
    RPCPutSizedBlock(stream, m_Wire.textASize, m_Wire.textABuffer);       // / 06d8fdcc
    RPCPutSizedBlock(stream, m_Wire.textBSize, m_Wire.textBBuffer);       // / 06d8fe62

    // The sentinel is dereferenced untested: count and list size move together
    // (FUN_06d8fc10), so a non-zero count means the list was built.
    if (m_Wire.count != 0) {
        const RPCMissionObjectiveNode* sentinel = m_Wire.objectives.m_Head;
        for (const RPCMissionObjectiveNode* node = sentinel->next;
             node != sentinel && !stream.Failed(); node = node->next) {
            // The value is used untested.
            const RPCMissionObjectiveRecord* record = node->value;
            stream.PutByte(record->state);
            RPCPutSizedBlock(stream, record->textSize, record->textBuffer);
        }
    }

    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerSetMissionObjectivesPacket::Decode(const unsigned char* buffer,
                                                                  unsigned int size,
                                                                  unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // 06d8fffb FUN_06da13c0 -- consumes nothing.

    unsigned int scratch = 0;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.missionID = scratch;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.count = scratch;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.missionType = scratch;
    if (!RPCGetSizedBlock(stream, m_Wire.textASize, m_Wire.textABuffer)) {
        return stream.GetError();                                     // FUN_06da1620
    }
    if (!RPCGetSizedBlock(stream, m_Wire.textBSize, m_Wire.textBBuffer)) {
        return stream.GetError();                                     // FUN_06da1620
    }

    for (unsigned int index = 0; index < m_Wire.count; ++index) {       // 06d900a9 / 06d9015f
        RPCMissionObjectiveRecord* record =
            static_cast<RPCMissionObjectiveRecord*>(
                ::operator new(sizeof(RPCMissionObjectiveRecord), std::nothrow));
                                                                      // 06d900c0 PUSH 0xc
        // The null test skips only the zeroing; the reads below store through the result
        // either way. Bytes 0..3 are uninitialised heap in retail; zeroed here.
        if (record != nullptr) {
            record->state = 0;
            record->Pad_0x01[0] = 0;
            record->Pad_0x01[1] = 0;
            record->Pad_0x01[2] = 0;
            record->textSize = 0;
            record->textBuffer = nullptr;
        }

        // Retail quirk: both error exits abandon the unlinked record (and any text block
        // already allocated) without freeing it; reproduced.
        unsigned char small8 = 0;
        if (!stream.GetByte(small8)) {                                // 06d900e0 / 06d90101
            return stream.GetError();
        }
        record->state = small8;
        if (!RPCGetSizedBlock(stream, record->textSize, record->textBuffer)) {
            return stream.GetError();
        }
        // Insert before the sentinel, then bump the list's m_Size.
        m_Wire.objectives.PushBack(record);
    }

    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x41 FLPACKET_SERVER_BURNFUSE -- LAB_06dac3c0 / LAB_06dac5c0
//
// Constructor FUN_06d9e5a0, header 0x20041, vtable 06db528c = { dtor FUN_06d9af50 (the
// base's -- BURNFUSE owns nothing), Encode LAB_06dac3c0, Decode LAB_06dac5c0,
// IServerImpl::GetServerStats }.
//
// Wire layout, one field per payload slot in payload order:
//     dword  payload+0x00  sourceID
//     dword  payload+0x04  objectID
//     dword  payload+0x08  fuseID
//     word   payload+0x0c  subObjID (ctor seeds COMMON.DLL SUBOBJ_ID_NONE)
//     float  payload+0x10  atTBits
//     float  payload+0x14  lifetimeBits (ctor seeds -1.0f)
//     byte   payload+0x18  lit
// 0x1c == 0x3c - 0x20, the registry size.
//
// The two floats go out through FLD/FSTP and come back as plain dwords, no FMUL: four raw
// bytes both ways, so PutDword is faithful.
//
// In single player packets are queued by pointer and neither slot is called.
// ===========================================================================

// 0x06dac3c0 / 0x06dac5c0 -- ch2 0x41 BURNFUSE, seven flat fields. In rpc_wire_ch2.cpp.
unsigned int CServerBurnFusePacket::Encode(unsigned char** bufferHolder,
                                                      unsigned int capacity,
                                                      unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));   // FUN_06da1380
    if (!stream.PutDword(m_Wire.sourceID)) {
        return CRPCMarshalStream::ENCODE_OVERFLOW;
    }
    if (!stream.PutDword(m_Wire.objectID)) {
        return CRPCMarshalStream::ENCODE_OVERFLOW;
    }
    if (!stream.PutDword(m_Wire.fuseID)) {
        return CRPCMarshalStream::ENCODE_OVERFLOW;
    }
    if (!stream.PutWord(m_Wire.subObjID)) {
        return CRPCMarshalStream::ENCODE_OVERFLOW;
    }
    if (!stream.PutDword(m_Wire.atTBits)) {                       // FLD/FSTP in retail
        return CRPCMarshalStream::ENCODE_OVERFLOW;
    }
    if (!stream.PutDword(m_Wire.lifetimeBits)) {                       // FLD/FSTP in retail
        return CRPCMarshalStream::ENCODE_OVERFLOW;
    }
    if (!stream.PutByte(m_Wire.lit)) {
        return CRPCMarshalStream::ENCODE_OVERFLOW;
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerBurnFusePacket::Decode(const unsigned char* buffer,
                                                      unsigned int size, unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);

    if (!stream.GetDword(m_Wire.sourceID)) {
        return stream.GetError();
    }
    if (!stream.GetDword(m_Wire.objectID)) {
        return stream.GetError();
    }
    if (!stream.GetDword(m_Wire.fuseID)) {
        return stream.GetError();
    }
    if (!stream.GetWord(m_Wire.subObjID)) {
        return stream.GetError();
    }
    if (!stream.GetDword(m_Wire.atTBits)) {
        return stream.GetError();
    }
    if (!stream.GetDword(m_Wire.lifetimeBits)) {
        return stream.GetError();
    }
    if (!stream.GetByte(m_Wire.lit)) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// Slot addresses (vtable, Encode and Decode labels) of the types below:
//   ch2 0x07 LAUNCH                  vtable 06db50ec  enc LAB_06daab40  dec LAB_06daad40
//   ch2 0x22 SYSTEM_SWITCH_IN        vtable 06db505c  enc LAB_06da9260  dec LAB_06da9430
//   ch2 0x2b SETGROUPFEELINGS        vtable 06db3d30  enc LAB_06d91890  dec LAB_06d91a40
//   ch2 0x32 REQUESTSPACESCRIPT      vtable 06db3ff8  enc LAB_06d986e0  dec LAB_06d98850
//   ch2 0x34 REPLACEMISSIONOBJECTIVE vtable 06db512c  enc LAB_06dab4b0  dec LAB_06dab630
//   ch2 0x4b SET_CAMERA              vtable 06db514c  enc LAB_06dab780  dec LAB_06dab960
//   ch2 0x4d LOADHINT                vtable 06db3cd0  enc LAB_06d90a50  dec LAB_06d90ba0
//   ch2 0x4e SETDIRECTIVE            vtable 06db509c  enc LAB_06d90d10  dec LAB_06d90f70
//   ch2 0x52 PLAYERLIST              vtable 06db4038  enc LAB_06d99990  dec LAB_06d99b60
//   ch2 0x55 OBJECTCARGOUPDATE       vtable 06db531c  enc LAB_06dad9b0  dec LAB_06dadb80
//   ch2 0x57 SET_MUSIC               vtable 06db533c  enc LAB_06dadd60  dec LAB_06dadf30

// ===========================================================================
// ch2 0x55 and ch2 0x57 have equal-length bodies but different field lists:
// ch2 0x55 is { dword, dword, word, word, float, byte } == 17 wire bytes; ch2 0x57 is
// { dword, dword, dword, dword, byte, float } == 21.
// ===========================================================================

// ===========================================================================
// The remaining 22 codec slots, and the twelve per-type dump slots.
//
// rpc_wire_ch1.cpp and rpc_wire_ch2.cpp hold the thirteen channel-1 / channel-2 pairs,
// rpc_wire_ch3.cpp the nine channel-3 pairs and rpc_packet_dump.cpp the dumps. Every one of the
// 162 registered types has its real vtable +0x04 / +0x08 body. The three retail asymmetries
// they reproduce -- ch1 0x1b's second block length, ch2 0x2b's missing relation count and
// ch2 0x32's unallocated destination -- are written up in docs/re/packet_format_quirks.md.
// ===========================================================================

// ===========================================================================
// ch2 0x07 FLPACKET_SERVER_LAUNCH -- LAB_06daab40 (213) / LAB_06daad40 (159).
//
// dword, dword, dword, Vector, Quaternion. The aggregates move through FUN_06d8f510 (three
// dwords) and FUN_06d8f4f0 (four dwords) in index order -- the same bytes as the field list
// below. (FUN_06d91160 is a third copy of the three-dword copier.)
// ===========================================================================
unsigned int CServerLaunchPacket::Encode(unsigned char** bufferHolder,
                                                    unsigned int capacity, unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.shipID);
    stream.PutDword(m_Wire.launchObjID);
    stream.PutDword(m_Wire.launchPosIndex);
    stream.PutFloat(m_Wire.position.x);                                     // /06daac6e
    stream.PutFloat(m_Wire.position.y);
    stream.PutFloat(m_Wire.position.z);
    stream.PutFloat(m_Wire.orientation.w);                                  // /06daaccc
    stream.PutFloat(m_Wire.orientation.x);
    stream.PutFloat(m_Wire.orientation.y);
    stream.PutFloat(m_Wire.orientation.z);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerLaunchPacket::Decode(const unsigned char* buffer, unsigned int size,
                                                    unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.GetDword(m_Wire.shipID);
    stream.GetDword(m_Wire.launchObjID);
    stream.GetDword(m_Wire.launchPosIndex);
    // The aggregates are copied in dword by dword.
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.position.x));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.position.y));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.position.z));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.orientation.w));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.orientation.x));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.orientation.y));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.orientation.z));
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x22 FLPACKET_SERVER_SYSTEM_SWITCH_IN -- LAB_06da9260 (190) / LAB_06da9430 (143).
// The same shape as LAUNCH minus one leading dword.
// ===========================================================================
unsigned int CServerSystemSwitchInPacket::Encode(unsigned char** bufferHolder,
                                                              unsigned int capacity,
                                                              unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.shipID);
    stream.PutDword(m_Wire.jumpObjTypeBits);
    stream.PutFloat(m_Wire.position.x);                                     // /06da935c
    stream.PutFloat(m_Wire.position.y);
    stream.PutFloat(m_Wire.position.z);
    stream.PutFloat(m_Wire.orientation.w);                                  // /06da93ba
    stream.PutFloat(m_Wire.orientation.x);
    stream.PutFloat(m_Wire.orientation.y);
    stream.PutFloat(m_Wire.orientation.z);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerSystemSwitchInPacket::Decode(const unsigned char* buffer,
                                                              unsigned int size,
                                                              unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.GetDword(m_Wire.shipID);
    stream.GetDword(m_Wire.jumpObjTypeBits);
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.position.x));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.position.y));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.position.z));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.orientation.w));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.orientation.x));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.orientation.y));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.orientation.z));
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x2b FLPACKET_SERVER_SETGROUPFEELINGS -- LAB_06d91890 (180) / LAB_06d91a40 (223).
//
// The vtable is 06db3d30 (the constructor's second store), not the intermediate base
// 06db4fbc it writes first.
//
// Retail bug, reproduced: the encoder never writes the relation count its own decoder
// reads. It emits nameSize, the name bytes (skipped when nameSize == 0) and, if the list's
// low size word is non-zero, each element's feelingBits then groupID -- but no count. The
// decoder reads a word count after the name. The decoder's bounds checks stop a bogus
// count; "fixing" it would put bytes on the wire retail does not
// (docs/re/packet_format_quirks.md).
// ===========================================================================
unsigned int CServerSetGroupFeelingsPacket::Encode(unsigned char** bufferHolder,
                                                              unsigned int capacity,
                                                              unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    if (!stream.PutDword(m_Wire.nameSize)) {                                // 06d91903
        return stream.GetError();
    }
    if (m_Wire.nameSize != 0) {                                             // 06d91912
        if (!stream.PutBytes(m_Wire.name, m_Wire.nameSize)) {                  // 06d91949
            return stream.GetError();
        }
    }
    // Only the low word of the size is tested, so a list of exactly 0x10000 elements is
    // treated as empty. Kept. The dummy is dereferenced untested.
    if ((unsigned short)(m_Wire.relations.m_Size & 0xffffu) != 0) {
        for (const RPCRelationNode* node = m_Wire.relations.m_Head->next;
             node != m_Wire.relations.m_Head && !stream.Failed(); node = node->next) {
            const RPCRelation* relation = node->value;
            if (relation == nullptr) {
                continue;
            }
            stream.PutDword(relation->feelingBits);                        // FLD/FSTP
            stream.PutDword(relation->groupID);
        }
    }
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerSetGroupFeelingsPacket::Decode(const unsigned char* buffer,
                                                              unsigned int size,
                                                              unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    if (!stream.GetDword(m_Wire.nameSize)) {                                // 06d91aba
        return stream.GetError();
    }
    // Unconditional bare operator new, before the byte run's check.
    m_Wire.name = static_cast<char*>(
        ::operator new(m_Wire.nameSize, std::nothrow));
    if (!stream.GetBytes(m_Wire.name, m_Wire.nameSize)) {                     // 06d91afe
        return stream.GetError();
    }
    unsigned short count = 0;
    if (!stream.GetWord(count)) {                                         // 06d91b3b
        return stream.GetError();
    }
    for (unsigned short index = 0; index < count; ++index) {              // 06d91b4a
        // Retail quirk: operator new(8) before the two reads; a failed bounds check leaks
        // the element.
        RPCRelation* relation = static_cast<RPCRelation*>(
            ::operator new(sizeof(RPCRelation), std::nothrow));
        if (!stream.GetDword(relation->feelingBits)) {                     // 06d91b86
            return stream.GetError();
        }
        if (!stream.GetDword(relation->groupID)) {                     // 06d91bae
            return stream.GetError();
        }
        // operator new(0xc) node; bumps the size at packet+0x30.
        m_Wire.relations.Link(relation);
    }
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x32 FLPACKET_SERVER_REQUESTSPACESCRIPT -- LAB_06d986e0 (148) / LAB_06d98850 (136).
//
// { dword objectID, dword nameSize, nameSize bytes }. Position and camera mode
// (payload+0x08..+0x14) never reach the wire.
//
// Retail bug, reproduced: the decoder copies into name (packet+0x38) without allocating
// it, and the constructor zeroes it -- on a fresh packet a copy to address zero. Retail
// gets away with it because this codec never runs in single player.
// ===========================================================================
unsigned int CServerRequestSpaceScriptPacket::Encode(unsigned char** bufferHolder,
                                                                unsigned int capacity,
                                                                unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.objectID);
    if (!stream.PutDword(m_Wire.nameSize)) {                                // 06d98787
        return stream.GetError();
    }
    if (m_Wire.nameSize != 0) {                                             // 06d98796 JBE
        if (!stream.PutBytes(m_Wire.name, m_Wire.nameSize)) {                  // 06d987d4
            return stream.GetError();
        }
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerRequestSpaceScriptPacket::Decode(const unsigned char* buffer,
                                                                unsigned int size,
                                                                unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.GetDword(m_Wire.objectID);
    if (!stream.GetDword(m_Wire.nameSize)) {                                // 06d988ea
        return stream.GetError();
    }
    if (m_Wire.nameSize != 0) {                                             // 06d988ed
        // Bounds check, then an untested copy into packet+0x38: GetBytes.
        if (!stream.GetBytes(m_Wire.name, m_Wire.nameSize)) {
            return stream.GetError();
        }
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x34 FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE -- LAB_06dab4b0 (150) /
// LAB_06dab630 (110).
//
// { dword, dword, dword textSize, textSize bytes }; the decoder reads the contiguous
// {textSize, textBuffer} pair at payload+0x08 with FUN_06da1620.
// ===========================================================================
unsigned int CServerReplaceMissionObjectivePacket::Encode(unsigned char** bufferHolder,
                                                                     unsigned int capacity,
                                                                     unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.missionID);
    stream.PutDword(m_Wire.state);
    if (!RPCPutSizedBlock(stream, m_Wire.textSize, m_Wire.textBuffer)) {      // 06dab572/06dab5af
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerReplaceMissionObjectivePacket::Decode(const unsigned char* buffer,
                                                                     unsigned int size,
                                                                     unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.GetDword(m_Wire.missionID);
    stream.GetDword(m_Wire.state);
    if (!RPCGetSizedBlock(stream, m_Wire.textSize, m_Wire.textBuffer)) {      // 06dab6d0
        return stream.Failed() ? stream.GetError()
                               : CRPCMarshalStream::DECODE_OVERRUN;
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x4b FLPACKET_SERVER_SET_CAMERA -- LAB_06dab780 (190) / LAB_06dab960 (141).
// Vector, Quaternion, float, float -- no leading scalars.
// ===========================================================================
unsigned int CServerSetCameraPacket::Encode(unsigned char** bufferHolder,
                                                        unsigned int capacity,
                                                        unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(*reinterpret_cast<const unsigned int*>(&m_Wire.position.x));   // /06dab81a
    stream.PutDword(*reinterpret_cast<const unsigned int*>(&m_Wire.position.y));
    stream.PutDword(*reinterpret_cast<const unsigned int*>(&m_Wire.position.z));
    stream.PutDword(*reinterpret_cast<const unsigned int*>(&m_Wire.orient.w));     // /06dab878
    stream.PutDword(*reinterpret_cast<const unsigned int*>(&m_Wire.orient.x));
    stream.PutDword(*reinterpret_cast<const unsigned int*>(&m_Wire.orient.y));
    stream.PutDword(*reinterpret_cast<const unsigned int*>(&m_Wire.orient.z));
    // These two go through the x87 stack; the seven above are plain dword moves.
    stream.PutFloat(m_Wire.fov);
    stream.PutFloat(m_Wire.aspect);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerSetCameraPacket::Decode(const unsigned char* buffer,
                                                        unsigned int size, unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.position.x));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.position.y));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.position.z));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.orient.w));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.orient.x));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.orient.y));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.orient.z));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.fov));
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.aspect));
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x4d FLPACKET_SERVER_LOADHINT -- LAB_06d90a50 (134) / LAB_06d90ba0 (140).
//
// { dword size, dword kind, size bytes } -- not the FUN_06da1620 pair: the block follows
// both scalars. The decoder allocates by the size read first.
// ===========================================================================
unsigned int CServerLoadHintPacket::Encode(unsigned char** bufferHolder,
                                                      unsigned int capacity,
                                                      unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.size);
    if (!stream.PutDword(m_Wire.kind)) {                                    // 06d90ae8
        return stream.GetError();
    }
    // No zero-length guard on either side of this type.
    if (!stream.PutBytes(m_Wire.buffer, m_Wire.size)) {                        // 06d90b25
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerLoadHintPacket::Decode(const unsigned char* buffer,
                                                      unsigned int size, unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.GetDword(m_Wire.size);
    if (!stream.GetDword(m_Wire.kind)) {                                    // 06d90c3c
        return stream.GetError();
    }
    // Unconditional, before the run's own bounds check.
    m_Wire.buffer = ::operator new(m_Wire.size, std::nothrow);                // bare
    if (!stream.GetBytes(m_Wire.buffer, m_Wire.size)) {                       // 06d90c7f
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x4e FLPACKET_SERVER_SETDIRECTIVE -- LAB_06d90d10 (176) / LAB_06d90f70 (156).
//
// The whole 0x94-byte payload, no permutation. The encoder reserves 0x94 once, rebuilds
// the struct on its stack field by field and copies it out with FUN_06d911b0 (a 0x94-byte
// member-wise assignment); the decoder writes wire+n to payload+n.
//
// The three bytes after the byte fields at wire+0x08 and wire+0x90 are never touched:
// retail's stack temporary ships stack residue there. PutGap / GetGap leave the
// destination alone, the closest model.
// ===========================================================================
unsigned int CServerSetDirectivePacket::Encode(unsigned char** bufferHolder,
                                                          unsigned int capacity,
                                                          unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    // The four runs add up to exactly 0x94.
    stream.PutBytes(&m_Wire.directiveKind, 0x09u);                          // wire+0x00..0x08
    stream.PutGap(0x03u);                                                 // wire+0x09..0x0b
    stream.PutBytes(&m_Wire.delaySeconds, 0x85u);                           // wire+0x0c..0x90
    stream.PutGap(0x03u);                                                 // wire+0x91..0x93
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerSetDirectivePacket::Decode(const unsigned char* buffer,
                                                          unsigned int size,
                                                          unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.GetBytes(&m_Wire.directiveKind, 0x09u);                          // wire+0x00..0x08
    stream.GetGap(0x03u);
    stream.GetBytes(&m_Wire.delaySeconds, 0x85u);                           // wire+0x0c..0x90
    stream.GetGap(0x03u);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x52 FLPACKET_SERVER_PLAYERLIST -- LAB_06d99990 (205) / LAB_06d99b60 (170).
//
// { dword kind, dword playerID, byte alreadyPresent, byte N, 2*N bytes } where
//
//     N = (name == nullptr) ? 0 : (unsigned char)(wcslen(name) + 1)
//
// with the + 1 applied after truncation to a byte: the terminator is counted, and a name
// of 255 wide characters wraps to N == 0 and travels as no name.
//
// The decoder uses MSVCRT malloc(2*N), untested; ~CServerPlayerListPacket frees
// with ::free. When N is zero name is left as it was.
// ===========================================================================
unsigned int CServerPlayerListPacket::Encode(unsigned char** bufferHolder,
                                                        unsigned int capacity,
                                                        unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.kind);
    stream.PutDword(m_Wire.playerID);
    if (!stream.PutByte(m_Wire.alreadyPresent)) {                               // 06d99a5f
        return stream.GetError();
    }
    unsigned char count = 0;
    if (m_Wire.name != nullptr) {
        unsigned int length = 0;
        while (m_Wire.name[length] != 0) {
            ++length;
        }
        count = (unsigned char)(((unsigned char)(length & 0xffu)) + 1u);
    }
    if (!stream.PutByte(count)) {                                         // 06d99a9f
        return stream.GetError();
    }
    if (count != 0) {
        if (!stream.PutBytes(m_Wire.name, (unsigned int)count * 2u)) {       // 06d99add
            return stream.GetError();
        }
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerPlayerListPacket::Decode(const unsigned char* buffer,
                                                        unsigned int size, unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.GetDword(m_Wire.kind);
    stream.GetDword(m_Wire.playerID);
    stream.GetByte(m_Wire.alreadyPresent);
    unsigned char count = 0;
    if (!stream.GetByte(count)) {                                         // 06d99c39
        return stream.GetError();
    }
    if (count != 0) {                                                     // 06d99c40
        const unsigned int bytes = (unsigned int)count * 2u;
        // Never tested.
        m_Wire.name = static_cast<wchar_t*>(::malloc(bytes));
        if (!stream.GetBytes(m_Wire.name, bytes)) {                         // 06d99c87
            return stream.GetError();
        }
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x55 FLPACKET_SERVER_OBJECTCARGOUPDATE -- LAB_06dad9b0 (207) / LAB_06dadb80 (166).
// dword, dword, word, word, float, byte. See the twin note at the head of this file.
// ===========================================================================
unsigned int CServerObjectCargoUpdatePacket::Encode(unsigned char** bufferHolder,
                                                               unsigned int capacity,
                                                               unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.objectID);
    stream.PutDword(m_Wire.archID);
    stream.PutWord(m_Wire.equipID);
    stream.PutWord(m_Wire.count);
    stream.PutFloat(m_Wire.status);                                         // FLD/FSTP
    stream.PutByte(m_Wire.mission);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerObjectCargoUpdatePacket::Decode(const unsigned char* buffer,
                                                               unsigned int size,
                                                               unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.GetDword(m_Wire.objectID);
    stream.GetDword(m_Wire.archID);
    stream.GetWord(m_Wire.equipID);
    stream.GetWord(m_Wire.count);
    // Read back as a plain dword, not through the x87 stack.
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.status));
    stream.GetByte(m_Wire.mission);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x57 FLPACKET_SERVER_SET_MUSIC -- LAB_06dadd60 (207) / LAB_06dadf30 (166).
// dword, dword, dword, dword, byte, float. Not the same list as ch2 0x55.
// ===========================================================================
unsigned int CServerSetMusicPacket::Encode(unsigned char** bufferHolder,
                                                       unsigned int capacity,
                                                       unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    stream.PutDword(m_Wire.spaceMusic);
    stream.PutDword(m_Wire.dangerMusic);
    stream.PutDword(m_Wire.battleMusic);
    stream.PutDword(m_Wire.overrideMusic);
    stream.PutByte(m_Wire.noLoop);
    stream.PutFloat(m_Wire.fade);                                     // FLD/FSTP
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CServerSetMusicPacket::Decode(const unsigned char* buffer,
                                                       unsigned int size, unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    stream.GetDword(m_Wire.spaceMusic);
    stream.GetDword(m_Wire.dangerMusic);
    stream.GetDword(m_Wire.battleMusic);
    stream.GetDword(m_Wire.overrideMusic);
    stream.GetByte(m_Wire.noLoop);
    stream.GetDword(*reinterpret_cast<unsigned int*>(&m_Wire.fade));
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x05 FLPACKET_SERVER_DAMAGEOBJECT -- LAB_06d90480 / LAB_06d906c0, the slots of vtable
// 06db3cb0 (ctor FUN_06d9c8d0, routing header 0x20005, dtor FUN_06d909b0).
//
// Payload: +0x00 objectID, then a DamageList in place at +0x04 (allocator byte, dummy at
// +0x08, Size +0x0c, bDestroyed +0x10, Cause +0x14, InflictorId +0x18, InflictorOwner +0x1c).
//
// Wire layout -- THE ORDER IS NOT THE STRUCT ORDER; the list's count travels FOURTH:
//     dword  payload+0x00  objectID
//     byte   payload+0x10  bDestroyed
//     dword  payload+0x14  Cause
//     dword  payload+0x18  InflictorId
//     word   payload+0x0c  Entries.Size (low word)
//     per entry: word SubObjId, byte Fate (low byte), float HitPts
// payload+0x1c (InflictorOwner) never travels.
//
// The encoder LOADS all three entry fields before writing any, so the float is read FIRST and
// written LAST (its error exit pops the float still on the x87 stack). The decoder reads word,
// byte, float into a stack temporary and only then allocates the node, so it leaks nothing.
//
// Retail seeds that temporary with SUBOBJ_ID_NONE, -1.0f, 0 using a WORD store into the first
// DWORD slot, and copies the whole dword into the node: the upper two bytes (padding behind
// SubObjId) carry stack residue. The port's DamageEntry ctor builds the node; nothing reads
// that half.
//
// THE DECODER APPENDS: it never clears the list, the count is only the (unsigned) loop bound,
// and the size is incremented per element.
// ===========================================================================

// 0x06d90480 / 0x06d906c0 -- ch2 0x05 DAMAGEOBJECT: three scalars, then the list's count
// and one { word, byte, float } per DamageEntry.
unsigned int CDAPDamageSpaceObj::Encode(unsigned char** bufferHolder,
                                                          unsigned int capacity,
                                                          unsigned int* outLength) {
    const DamageList& damage = m_Wire.damage;

    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    if (!stream.PutDword(m_Wire.objectID)) {
        return CRPCMarshalStream::ENCODE_OVERFLOW;
    }
    // DamageList+0x0c, moved as a byte.
    if (!stream.PutByte(damage.bDestroyed ? 1u : 0u)) {
        return CRPCMarshalStream::ENCODE_OVERFLOW;
    }
    if (!stream.PutDword(static_cast<unsigned int>(damage.Cause))) {
        return CRPCMarshalStream::ENCODE_OVERFLOW;
    }
    if (!stream.PutDword(damage.InflictorId)) {
        return CRPCMarshalStream::ENCODE_OVERFLOW;
    }
    // Only the LOW WORD of the list's size.
    const unsigned int count = static_cast<unsigned int>(damage.Entries.size());
    if (!stream.PutWord((unsigned short)(count & 0xffffu))) {
        return CRPCMarshalStream::ENCODE_OVERFLOW;
    }
    // The list the packet ctor built, walked untested.
    for (std::list<DamageEntry>::const_iterator it = damage.Entries.begin();
         it != damage.Entries.end(); ++it) {
        if (!stream.PutWord(it->SubObjId)) {
            return CRPCMarshalStream::ENCODE_OVERFLOW;
        }
        // The low byte of the fate.
        if (!stream.PutByte((unsigned char)(static_cast<unsigned int>(it->Fate) & 0xffu))) {
            return CRPCMarshalStream::ENCODE_OVERFLOW;
        }
        if (!stream.PutFloat(it->HitPts)) {
            return CRPCMarshalStream::ENCODE_OVERFLOW;
        }
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CDAPDamageSpaceObj::Decode(const unsigned char* buffer,
                                                          unsigned int size,
                                                          unsigned int* outLength) {
    DamageList& damage = m_Wire.damage;

    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);

    if (!stream.GetDword(m_Wire.objectID)) {
        return stream.GetError();
    }
    unsigned char destroyed = 0;
    if (!stream.GetByte(destroyed)) {
        return stream.GetError();
    }
    damage.bDestroyed = (destroyed != 0);
    unsigned int cause = 0;
    if (!stream.GetDword(cause)) {
        return stream.GetError();
    }
    damage.Cause = static_cast<DamageCause>(cause);
    if (!stream.GetDword(damage.InflictorId)) {
        return stream.GetError();
    }
    unsigned short count = 0;
    if (!stream.GetWord(count)) {
        return stream.GetError();
    }
    for (unsigned int index = 0; index < (unsigned int)count; ++index) {
        // Retail seeds the temporary with SUBOBJ_ID_NONE, -1.0f and 0; all three are
        // overwritten below.
        DamageEntry entry;
        if (!stream.GetWord(entry.SubObjId)) {
            return stream.GetError();
        }
        unsigned char fate = 0;
        if (!stream.GetByte(fate)) {
            return stream.GetError();
        }
        entry.Fate = static_cast<DamageEntry::SubObjFate>(fate);
        if (!stream.GetFloat(entry.HitPts)) {
            return stream.GetError();
        }
        // The node is made only AFTER all three fields are in hand; the list is APPENDED to
        // and its size (the port's DamageList::Count) incremented per element.
        damage.Entries.push_back(entry);
        ++damage.Count;
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}
