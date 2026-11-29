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
unsigned int FPacket_FLPACKET_SERVER_CREATELOOT::Encode(unsigned char** BufferHolder,
                                                        unsigned int Capacity,
                                                        unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));   // FUN_06da1380
    Stream.PutDword(Wire.OwnerId);                          // payload+0x00
    Stream.PutByte(Wire.Kind);                           // payload+0x04

    // Only the low byte of the list's Size travels; zero skips the loop.
    const unsigned char Count = (unsigned char)(Wire.Items.Size & 0xffu);
    Stream.PutByte(Count);
    if (Count != 0) {
        // 06d929bd dereferences the dummy node with no null check. A non-zero count
        // means PushBackLoot has built it.
        for (const FRpcLootWireNode* Node = Wire.Items.Head->Next;
             Node != Wire.Items.Head && !Stream.Failed(); Node = Node->Next) {
            const FRpcLootWireRecord& Record = Node->Value;
            Stream.PutDword(Record.LootId);
            Stream.PutWord(Archetype::LargeIDToSmallID(Record.ContentsNickname));
            Stream.PutDword(Record.ContentsHitPtsBits);                                   // FSTP
            Stream.PutWord(Record.Units);
            Stream.PutWord(Archetype::LargeIDToSmallID(Record.ContainerNickname));
            Stream.PutDword(Record.HitPtsBits);                                   // FSTP
            Stream.PutDword(Record.NameOverride);
            Stream.PutBytes(&Record.PosXBits, 12);
            if (SinglePlayer()) {                                                 // 06d92b7f / 06d92b87
                Stream.PutBytes(&Record.VelXBits, 12);
                Stream.PutBytes(&Record.OrientWBits, 16);
            }
            Stream.PutByte(Record.bMarkedBy);
            Stream.PutByte(Record.bTemporary);
        }
    }
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    // The byte-statistics tail runs on the success path only.
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_CREATELOOT::Decode(const unsigned char* Buffer,
                                                        unsigned int Size, unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    // The dispatcher already consumed the two header bytes; the decoder's length excludes
    // them.

    unsigned int Scratch = 0;
    if (!Stream.GetDword(Scratch)) {
        return Stream.GetError();
    }
    Wire.OwnerId = Scratch;
    unsigned char Small8 = 0;
    if (!Stream.GetByte(Small8)) {
        return Stream.GetError();
    }
    Wire.Kind = Small8;
    unsigned char Count = 0;
    if (!Stream.GetByte(Count)) {                              // 06d92dd7
        return Stream.GetError();
    }
    // Zero elements skip the loop; it counts with a byte.
    for (unsigned int Index = 0; Index < (unsigned int)Count; ++Index) {
        // Retail zeroes a 0x48-byte stack record; FUN_06d931c0 writes the identity
        // quaternion (1, 0, 0, 0) at record+0x34, the only non-zero default.
        FRpcLootWireRecord Fresh;
        unsigned char* Raw = reinterpret_cast<unsigned char*>(&Fresh);
        for (unsigned int b = 0; b < (unsigned int)sizeof(FRpcLootWireRecord); ++b) {
            Raw[b] = 0;
        }
        Fresh.OrientWBits = 0x3f800000u;

        // FUN_06d931f0 == std::list::insert(end(), record): the element is linked first
        // and filled in place, so a short buffer leaves a partially decoded element.
        PushBackLoot(Fresh);
        FRpcLootWireList* List = &Wire.Items;
        FRpcLootWireRecord& Record = List->Head->Prev->Value;

        unsigned short Small = 0;
        if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
        Record.LootId = Scratch;
        if (!Stream.GetWord(Small)) { return Stream.GetError(); }
        // Zero-extended, then converted.
        Record.ContentsNickname = Archetype::SmallIDToLargeID(Small);
        if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
        Record.ContentsHitPtsBits = Scratch;
        if (!Stream.GetWord(Small)) { return Stream.GetError(); }
        Record.Units = Small;
        if (!Stream.GetWord(Small)) { return Stream.GetError(); }
        Record.ContainerNickname = Archetype::SmallIDToLargeID(Small);
        if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
        Record.HitPtsBits = Scratch;
        if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
        Record.NameOverride = Scratch;
        if (!Stream.GetBytes(&Record.PosXBits, 12)) { return Stream.GetError(); }// 06d92fe7
        if (SinglePlayer()) {                                                     // 06d92ff1 / 06d92ff9
            if (!Stream.GetBytes(&Record.VelXBits, 12)) { return Stream.GetError(); }
            if (!Stream.GetBytes(&Record.OrientWBits, 16)) { return Stream.GetError(); }
        }
        if (!Stream.GetByte(Small8)) { return Stream.GetError(); }
        Record.bMarkedBy = Small8;
        if (!Stream.GetByte(Small8)) { return Stream.GetError(); }
        Record.bTemporary = Small8;
    }
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    // The byte-statistics tail runs on the success path only.
    RpcRecordDecodedPacket(PacketId, Stream.Length());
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
//     if (Affiliation != 0xffffffff) mask = Flag1
//     if (SinglePlayer()) {
//         if (DisplayNameLength != 0)   mask |= Flag4
//         if (*(int*)NameABuffer || *(int*)NameBBuffer)
//                                       mask |= Flag2
//         RelCount = Relations.Size
//         if (RelCount != 0)
//             mask |= (RelCount > 0xff) ? Flag10 : Flag8    (signed compare)
//     }
//     PutByte(mask)
//     PutDword(VibeHandle)
//     if (mask & Flag1) PutDword(Affiliation)
//     if (mask & Flag4) { PutByte((byte)DisplayNameLength)
//                         PutBytes(DisplayName, len * 2) }
//     if (mask & Flag2) { size+bytes of NameA
//                         size+bytes of NameB }
//     if (IsMPServer()) PutFloat(Attitude)
//     else if (RelCount != 0) {
//         (mask & Flag10) ? PutWord(count) : PutByte(count)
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

unsigned int FPacket_FLPACKET_SERVER_SETREPUTATION::Encode(unsigned char** BufferHolder,
                                                           unsigned int Capacity,
                                                           unsigned int* OutLength) {
    // Not const: the mask is written back into payload+0x34.

    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));   // FUN_06da1380

    const unsigned char Flag1 = (unsigned char)(Wire.MaskAffiliation & 0xffu);
    const unsigned char Flag2 = (unsigned char)(Wire.MaskNames & 0xffu);
    const unsigned char Flag4 = (unsigned char)(Wire.MaskDisplayName & 0xffu);
    const unsigned char Flag8 = (unsigned char)(Wire.MaskRelationsByte & 0xffu);
    const unsigned char Flag10 = (unsigned char)(Wire.MaskRelationsWord & 0xffu);

    unsigned char Mask = 0;
    if (Wire.Affiliation != kNoAffiliation) {                      // 06d91f14 CMP ...,-1
        Mask = Flag1;
    }
    unsigned int RelCount = 0;
    if (SinglePlayer()) {                                      // 06d91f28 / 06d91f30
        if (Wire.DisplayNameLength != 0) {                     // 06d91f35
            Mask = (unsigned char)(Mask | Flag4);
        }
        // Both buffers dereferenced untested; the marshaller always fills them.
        const unsigned int* NameAFirst = static_cast<const unsigned int*>(Wire.NameABuffer);
        const unsigned int* NameBFirst = static_cast<const unsigned int*>(Wire.NameBBuffer);
        if (*NameAFirst != 0 || *NameBFirst != 0) {
            Mask = (unsigned char)(Mask | Flag2);
        }
        RelCount = Wire.Relations.Size;
        if (RelCount != 0) {                                   // 06d91f68
            // Retail compares signed on an unsigned count. Kept signed.
            if ((int)RelCount > 0xff) {
                Mask = (unsigned char)(Mask | Flag10);
            } else {
                Mask = (unsigned char)(Mask | Flag8);
            }
        }
    }
    Wire.Flags = Mask;

    Stream.PutByte(Mask);
    Stream.PutDword(Wire.VibeHandle);                          // payload+0x38
    if ((Flag1 & Mask) != 0) {                                 // 06d91fef
        Stream.PutDword(Wire.Affiliation);
    }
    if ((Flag4 & Mask) != 0) {                                 // 06d92028
        Stream.PutByte((unsigned char)(Wire.DisplayNameLength & 0xffu));
        Stream.PutBytes(Wire.DisplayName, Wire.DisplayNameLength * 2u);
    }
    if ((Flag2 & Mask) != 0) {                                 // 06d920b4
        RpcPutSizedBlock(Stream, Wire.NameASize, Wire.NameABuffer);
        RpcPutSizedBlock(Stream, Wire.NameBSize, Wire.NameBBuffer);
    }
    if (IsMPServer()) {                                        // 06d921d0 / 06d921d8
        Stream.PutFloat(Wire.Attitude);                        // FLD/FSTP
    } else if (RelCount != 0) {                                // 06d92216
        if ((Flag10 & Mask) != 0) {                            // 06d92227
            Stream.PutWord((unsigned short)(RelCount & 0xffffu));
        } else {
            Stream.PutByte((unsigned char)(RelCount & 0xffu));
        }
        // The dummy is dereferenced untested; a non-zero count means it was built.
        for (const FRpcRelationNode* Node = Wire.Relations.Head->Next;
             Node != Wire.Relations.Head && !Stream.Failed(); Node = Node->Next) {
            // The value is used untested; the pair travels second field first.
            const FRpcRelation* Relation = Node->Value;
            Stream.PutDword(Relation->FeelingBits);
            Stream.PutDword(Relation->GroupId);
        }
    }
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    // The byte-statistics tail runs on the success path only.
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_SETREPUTATION::Decode(const unsigned char* Buffer,
                                                           unsigned int Size,
                                                           unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);

    const unsigned char Flag1 = (unsigned char)(Wire.MaskAffiliation & 0xffu);
    const unsigned char Flag2 = (unsigned char)(Wire.MaskNames & 0xffu);
    const unsigned char Flag4 = (unsigned char)(Wire.MaskDisplayName & 0xffu);
    const unsigned char Flag8 = (unsigned char)(Wire.MaskRelationsByte & 0xffu);
    const unsigned char Flag10 = (unsigned char)(Wire.MaskRelationsWord & 0xffu);

    unsigned char Mask = 0;
    if (!Stream.GetByte(Mask)) {                               // 06d923bd
        return Stream.GetError();
    }
    Wire.Flags = Mask;
    unsigned int Scratch = 0;
    if (!Stream.GetDword(Scratch)) {
        return Stream.GetError();
    }
    Wire.VibeHandle = Scratch;
    if ((Flag1 & Mask) != 0) {                                 // 06d923ef
        if (!Stream.GetDword(Scratch)) {
            return Stream.GetError();
        }
        Wire.Affiliation = Scratch;
    } else {
        Wire.Affiliation = kNoAffiliation;
    }

    if (SinglePlayer()) {                                      // 06d9242a / 06d92432
        if ((Flag4 & Mask) != 0) {                             // 06d9243b
            unsigned char Raw = 0;
            if (!Stream.GetByte(Raw)) {                        // 06d92466
                return Stream.GetError();
            }
            // Sign-extended into the dword length.
            const int Signed = (int)(signed char)Raw;
            Wire.DisplayNameLength = (unsigned int)Signed;
            // Retail quirk: a negative length is not refused; it reaches operator new and
            // the cursor check wrapped.
            const unsigned int Chars = (unsigned int)Signed;
            // Four bytes per character plus four, for a buffer used two bytes per
            // character. Bare new in retail.
            void* Block = ::operator new(Chars * 4u + 4u, std::nothrow);
            Wire.DisplayName = static_cast<wchar_t*>(Block);
            if (!Stream.GetBytes(Block, Chars * 2u)) {
                return Stream.GetError();
            }
            static_cast<unsigned short*>(Block)[Chars] = 0;
        } else {
            Wire.DisplayNameLength = 0;
        }
        if ((Flag2 & Mask) != 0) {                             // 06d924e9
            // FUN_06da1620 on payload+0x00 and payload+0x08, each a {size, buffer} pair.
            if (!RpcGetSizedBlock(Stream, Wire.NameASize, Wire.NameABuffer)) {
                return Stream.GetError();
            }
            if (!RpcGetSizedBlock(Stream, Wire.NameBSize, Wire.NameBBuffer)) {
                return Stream.GetError();
            }
        }
    }

    // SinglePlayer() again: the fork the encoder makes on IsMPServer() instead.
    if (SinglePlayer()) {
        const unsigned char Present = (unsigned char)(Flag8 | Flag10);      // OR
        if ((Mask & Present) != 0) {                                        // 06d9251e
            unsigned int Count = 0;
            if ((Mask & Flag10) != 0) {                                     // 06d92528
                unsigned short Wide = 0;
                if (!Stream.GetWord(Wide)) {                                // 06d9254f
                    return Stream.GetError();
                }
                Count = Wide;                                               // zero-extended
            } else {
                unsigned char Narrow = 0;
                if (!Stream.GetByte(Narrow)) {                              // 06d92581
                    return Stream.GetError();
                }
                Count = Narrow;                                             // MOVZX
            }
            for (unsigned int Index = 0; Index < Count; ++Index) {
                // Retail quirk: operator new(8) before the two reads; a failed bounds check
                // leaks the element.
                FRpcRelation* Relation = static_cast<FRpcRelation*>(
                    ::operator new(sizeof(FRpcRelation), std::nothrow));
                if (!Stream.GetDword(Scratch)) {
                    return Stream.GetError();
                }
                Relation->FeelingBits = Scratch;
                if (!Stream.GetDword(Scratch)) {
                    return Stream.GetError();
                }
                Relation->GroupId = Scratch;
                // operator new(0xc) node; bumps the list size.
                Wire.Relations.Link(Relation);
            }
        }
    } else {
        if (!Stream.GetFloat(Wire.Attitude)) {                              // 06d92689
            return Stream.GetError();                                       // LAB_06d92668
        }
    }
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    // The byte-statistics tail runs on the success path only.
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x54 FLPACKET_SERVER_MISCOBJUPDATE -- Encode LAB_06d98d30, Decode LAB_06d990d0
//
// Registry 0x6c, payload 0x4c: a 16-bit presence mask and nine optional members. The codec
// confirms payload+0x20 is a wide basic_string (count doubled, _Nullstr fallback
// [06db3190], decoder measures with wcslen) and payload+0x48 is the Ids count.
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
//     0x0100  byte   the Ids count, then that many dwords
//
// Bit 0x0080 is tested as the sign bit of the mask's low byte, and bit 0x0100 in the high
// byte; both are the same bits.
//
// The decoder takes the stored string length from wcslen of its terminated scratch copy,
// not from the wire count, so an embedded NUL truncates the string. Reproduced.
// ===========================================================================


unsigned int FPacket_FLPACKET_SERVER_MISCOBJUPDATE::Encode(unsigned char** BufferHolder,
                                                           unsigned int Capacity,
                                                           unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));   // FUN_06da1380
    const unsigned short Flags = Wire.Flags;
    Stream.PutWord(Flags);
    if ((Flags & kMiscObjUpdateFlagObjectId) != 0) {         // 06d98daf TEST ...,0x8
        Stream.PutDword(Wire.ObjectId);
    }
    if ((Flags & kMiscObjUpdateFlagPlayerId) != 0) {         // 06d98de4
        Stream.PutDword(Wire.PlayerId);
    }
    if ((Flags & kMiscObjUpdateFlagGroupId) != 0) {         // 06d98e19
        Stream.PutDword(Wire.GroupId);
    }
    if ((Flags & kMiscObjUpdateFlagMission) != 0) {               // 06d98e4e
        Stream.PutDword(Wire.MissionId);
        Stream.PutDword(Wire.MissionSetBy);
    }
    if ((Flags & kMiscObjUpdateFlagText) != 0) {               // 06d98eb2
        // Only the low word of the character count travels, and the same word doubled is
        // the byte run.
        const unsigned short Chars = (unsigned short)(Wire.Text.size() & 0xffffu);
        Stream.PutWord(Chars);
        // Retail's buffer pointer, or _Nullstr when never allocated: c_str().
        Stream.PutBytes(Wire.Text.c_str(), (unsigned int)Chars * 2u);
    }
    if ((Flags & kMiscObjUpdateFlagAffiliation) != 0) {         // 06d98f45
        Stream.PutDword(Wire.Affiliation);
    }
    if ((Flags & kMiscObjUpdateFlagRank) != 0) {         // 06d98f7c
        Stream.PutWord(Wire.Rank);
    }
    if ((Flags & kMiscObjUpdateFlagSystemId) != 0) {         // 06d98fb5 TEST AL,AL / JNS
        Stream.PutDword(Wire.SystemId);
    }
    if ((Flags & kMiscObjUpdateFlagIds) != 0) {                // 06d98fed TEST [+0x21],1
        Stream.PutByte(Wire.IdCount);
        // Walks Begin..End and ships every element whether or not the count byte agrees.
        for (std::vector<unsigned int>::const_iterator Id = Wire.Ids.begin();
             Id != Wire.Ids.end() && !Stream.Failed(); ++Id) {
            Stream.PutDword(*Id);
        }
    }
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    // The byte-statistics tail runs on the success path only.
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_MISCOBJUPDATE::Decode(const unsigned char* Buffer,
                                                           unsigned int Size,
                                                           unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);

    unsigned short Flags = 0;
    if (!Stream.GetWord(Flags)) {                              // 06d9913f
        return Stream.GetError();
    }
    Wire.Flags = Flags;
    unsigned int Scratch = 0;
    if ((Flags & kMiscObjUpdateFlagObjectId) != 0) {         // 06d99149 TEST AL,0x8
        if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
        Wire.ObjectId = Scratch;
    }
    if ((Flags & kMiscObjUpdateFlagPlayerId) != 0) {         // 06d9917b
        if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
        Wire.PlayerId = Scratch;
    }
    if ((Flags & kMiscObjUpdateFlagGroupId) != 0) {         // 06d991ab
        if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
        Wire.GroupId = Scratch;
    }
    if ((Flags & kMiscObjUpdateFlagMission) != 0) {               // 06d991db
        if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
        Wire.MissionId = Scratch;
        if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
        Wire.MissionSetBy = Scratch;
    }
    if ((Flags & kMiscObjUpdateFlagText) != 0) {               // 06d99235
        unsigned short WireChars = 0;
        if (!Stream.GetWord(WireChars)) {                      // 06d9925f
            return Stream.GetError();
        }
        // Bare MSVCRT malloc of count*2 + 2. Retail quirk: a failed bounds check leaks the
        // scratch buffer; only the success path frees it.
        const unsigned int Bytes = (unsigned int)WireChars * 2u;
        wchar_t* Temp = static_cast<wchar_t*>(malloc(Bytes + 2u));
        if (!Stream.GetBytes(Temp, Bytes)) {                   // 06d992b3
            return Stream.GetError();
        }
        Temp[WireChars] = 0;
        // The stored length comes from the terminator (wcslen), not the wire count.
        unsigned int Chars = 0;
        while (Temp[Chars] != 0) {
            ++Chars;
        }
        // Inlined basic_string::assign(Temp, Chars).
        Wire.Text.assign(Temp, (size_t)Chars);
        free(Temp);
    }
    if ((Flags & kMiscObjUpdateFlagAffiliation) != 0) {         // 06d9932e
        if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
        Wire.Affiliation = Scratch;
    }
    if ((Flags & kMiscObjUpdateFlagRank) != 0) {         // 06d99362
        unsigned short Word = 0;
        if (!Stream.GetWord(Word)) { return Stream.GetError(); }
        Wire.Rank = Word;
    }
    if ((Flags & kMiscObjUpdateFlagSystemId) != 0) {         // 06d99398 TEST AL,AL / JNS
        if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
        Wire.SystemId = Scratch;
    }
    if ((Flags & kMiscObjUpdateFlagIds) != 0) {                // 06d993cd TEST [+0x21],1
        unsigned char Count = 0;
        if (!Stream.GetByte(Count)) {                          // 06d993f8
            return Stream.GetError();
        }
        Wire.IdCount = Count;
        for (unsigned int Index = 0; Index < (unsigned int)Count; ++Index) {
            if (!Stream.GetDword(Scratch)) {                   // 06d9943a
                return Stream.GetError();
            }
            // Inlined vector::insert(End, 1, value).
            Wire.Ids.push_back(Scratch);
        }
    }
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    // The byte-statistics tail runs on the success path only.
    RpcRecordDecodedPacket(PacketId, Stream.Length());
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
// the sender and receiver (FRpcIdArrayBlock):
//
//     Body.Head        payload+0x0c   dword on the wire
//     Body.Body        payload+0x10   dword on the wire
//     Body.LeftHand    payload+0x14   never travels
//     Body.RightHand   payload+0x18   never travels
//     Body.Ids[0..7]   payload+0x1c   dwords, Count of them
//     Body.Count       payload+0x3c   low byte on the wire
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
//     payload+0x48  byte, BufferCount
//     payload+0x44  BufferCount dwords through a pointer
//     payload+0x4c  dword, only its low word travels
//     payload+0x50  float, quantised to one byte
//
// Easy to get backwards:
//  1. Body.Count is a dword tested signed, but only its low byte travels and it comes back
//     zero-extended. BufferCount is a byte read back sign-extended everywhere. Two
//     extensions in one packet.
//  2. The decoder owns the buffer: it frees any pointer already at payload+0x44, then
//     allocates BufferCount * 4. ~FPacket_FLPACKET_SERVER_SENDCOMM is the matching teardown.
//  3. payload+0x50 is quantised in two stages (x 0.1f, x 255.0, ftol) and decoded with the
//     single constant 1/25.5 after zero-extension: it covers [0,10] unsigned -- the
//     opposite of the orientation bytes in rpc_wire_ch1.cpp.
//
// Single player never calls either slot; the packet is queued by pointer.
// ===========================================================================

// payload+0x50 is declared as raw bits (the delivery path moves it as a stack dword); the
// codec needs a float, so the bytes are copied rather than type-punned.
static void RpcSendCommMoveFloatBits(void* Dest, const void* Source) {
    unsigned char* Out = static_cast<unsigned char*>(Dest);
    const unsigned char* In = static_cast<const unsigned char*>(Source);
    for (unsigned int i = 0; i < 4u; ++i) {
        Out[i] = In[i];
    }
}

// Retail quirk: the inline array is eight entries wide but both Ids loops are bounded by
// the count alone, re-read from payload+0x3c every pass and compared signed. A count above
// eight walks off the end of Ids (Ids[8] is the count); the port does the same.

unsigned int FPacket_FLPACKET_SERVER_SENDCOMM::Encode(unsigned char** BufferHolder,
                                                      unsigned int Capacity,
                                                      unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));   // FUN_06da1380

    Stream.PutDword(Wire.SenderId);
    Stream.PutDword(Wire.ReceiverId);
    Stream.PutDword(Wire.VoiceId);
    Stream.PutByte(Wire.bReceiverIsOwnShip);
    if (Wire.bReceiverIsOwnShip != 0) {                                // 06dad0ea / 06dad0ef JZ
        Stream.PutDword(Wire.Body.Head);
        Stream.PutDword(Wire.Body.Body);
        // The low byte of the dword count travels; the loop bound is the whole dword,
        // signed.
        Stream.PutByte((unsigned char)((unsigned int)Wire.Body.Count & 0xffu));
        const unsigned int* const IdSlots = Wire.Body.Ids;
        for (int Index = 0; Index < Wire.Body.Count && !Stream.Failed(); ++Index) {
            Stream.PutDword(IdSlots[Index]);
        }
    }
    Stream.PutDword(Wire.CaptionIds);
    Stream.PutByte(Wire.BufferCount);
    // The loop bound is the byte, signed.
    const int SignedBufferCount = (int)(signed char)Wire.BufferCount;
    if (SignedBufferCount > 0) {
        // payload+0x44 dereferenced untested.
        for (int Index = 0; Index < SignedBufferCount && !Stream.Failed(); ++Index) {
            Stream.PutDword(Wire.Buffer[Index]);
        }
    }
    // The dword's low half only.
    Stream.PutWord((unsigned short)(Wire.PermutationIds & 0xffffu));
    float Scaled = 0.0f;
    RpcSendCommMoveFloatBits(&Scaled, &Wire.DurationBits);
    Stream.PutQuantizedTwoStage(Scaled, FRpcMarshalStream::kTenthScale,
                                FRpcMarshalStream::kPercentScale);

    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_SENDCOMM::Decode(const unsigned char* Buffer,
                                                      unsigned int Size, unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    if (Stream.Failed()) {
        return Stream.GetError();
    }

    unsigned int Scratch = 0;
    unsigned short Small16 = 0;
    unsigned char Small8 = 0;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.SenderId = Scratch;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.ReceiverId = Scratch;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.VoiceId = Scratch;
    if (!Stream.GetByte(Small8)) { return Stream.GetError(); }
    Wire.bReceiverIsOwnShip = Small8;
    if (Small8 != 0) {                                         // 06dad40d JZ
        if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
        Wire.Body.Head = Scratch;
        if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
        Wire.Body.Body = Scratch;
        // Not on the wire; the decoder clears them.
        Wire.Body.LeftHand = 0;
        Wire.Body.RightHand = 0;
        if (!Stream.GetByte(Small8)) { return Stream.GetError(); }
        // Zero-extended into the dword.
        Wire.Body.Count = (int)(unsigned int)Small8;
        unsigned int* const IdSlots = Wire.Body.Ids;
        for (int Index = 0; Index < Wire.Body.Count; ++Index) {
            if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
            IdSlots[Index] = Scratch;
        }
    } else {
        // LAB_06dad4dd clears the whole id block except its Ids array.
        Wire.Body.Head = 0;
        Wire.Body.Body = 0;
        Wire.Body.LeftHand = 0;
        Wire.Body.RightHand = 0;
        Wire.Body.Count = 0;
    }
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.CaptionIds = Scratch;
    if (!Stream.GetByte(Small8)) { return Stream.GetError(); }
    Wire.BufferCount = Small8;

    // The old pointer is freed first, so a packet decoded twice does not leak.
    if (Wire.Buffer != nullptr) {
        ::operator delete(Wire.Buffer);
        Wire.Buffer = nullptr;
    }
    const int SignedBufferCount = (int)(signed char)Wire.BufferCount;
    // Retail quirk: bare operator new(count << 2) with no sign test, so 0x80..0xff reach it
    // as a negative count shifted left; zero allocates zero bytes. Only the loop is gated.
    Wire.Buffer = static_cast<unsigned int*>(
        ::operator new((unsigned int)SignedBufferCount << 2, std::nothrow));
    if (SignedBufferCount > 0) {
        for (int Index = 0; Index < SignedBufferCount; ++Index) {
            if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
            Wire.Buffer[Index] = Scratch;
        }
    }
    if (!Stream.GetWord(Small16)) { return Stream.GetError(); }
    // Zero-extended into the dword.
    Wire.PermutationIds = (unsigned int)Small16;
    float Scaled = 0.0f;
    if (!Stream.GetQuantizedUnsigned(Scaled, FRpcMarshalStream::kTenthInvScale)) {
        return Stream.GetError();
    }
    RpcSendCommMoveFloatBits(&Wire.DurationBits, &Scaled);

    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// ===========================================================================
// The orientation fields below are declared as raw dwords (the payload marshallers copy
// argument dwords into them) while the codec does FLD / FMUL / ftol on them; these two
// convert. rpc_containers.cpp has its own static pair.
// ===========================================================================
static float RpcCreateBitsToFloat(unsigned int Bits) {
    float Value = 0.0f;
    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static unsigned int RpcCreateFloatToBits(float Value) {
    unsigned int Bits = 0;
    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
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

unsigned int FPacket_FLPACKET_SERVER_CREATEGUIDED::Encode(unsigned char** BufferHolder,
                                                          unsigned int Capacity,
                                                          unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));   // FUN_06da1380
    Stream.PutWord(Archetype::LargeIDToSmallID(Wire.ArchetypeNickname));     // / 06da8564
    Stream.PutDword(Wire.OwnerId);
    Stream.PutWord(Wire.SubObjId);
    Stream.PutDword(Wire.TargetId);
    Stream.PutWord(Wire.TargetSubObjId);
    Stream.PutDword(Wire.ObjId);
    Stream.PutBytes(&Wire.PosXBits, 12);
    Stream.PutQuantized(RpcCreateBitsToFloat(Wire.OrientXBits),
                        FRpcMarshalStream::kOrientationScale);        // > 06da8709
    Stream.PutQuantized(RpcCreateBitsToFloat(Wire.OrientYBits),
                        FRpcMarshalStream::kOrientationScale);        // > 06da8738
    Stream.PutQuantized(RpcCreateBitsToFloat(Wire.OrientZBits),
                        FRpcMarshalStream::kOrientationScale);        // > 06da8767
    Stream.PutQuantized(RpcCreateBitsToFloat(Wire.OrientWBits),
                        FRpcMarshalStream::kOrientationScale);        // > 06da8792

    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_CREATEGUIDED::Decode(const unsigned char* Buffer,
                                                          unsigned int Size,
                                                          unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);

    Wire.OwnerPlayer = 0;
    unsigned short Small16 = 0;
    unsigned int Scratch = 0;
    if (!Stream.GetWord(Small16)) { return Stream.GetError(); }
    // Zero-extended before the call.
    Wire.ArchetypeNickname = Archetype::SmallIDToLargeID(Small16);
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.OwnerId = Scratch;
    if (!Stream.GetWord(Small16)) { return Stream.GetError(); }
    Wire.SubObjId = Small16;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.TargetId = Scratch;
    if (!Stream.GetWord(Small16)) { return Stream.GetError(); }
    Wire.TargetSubObjId = Small16;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.ObjId = Scratch;
    if (!Stream.GetBytes(&Wire.PosXBits, 12)) {                     // 06da8983 FUN_06d8f510
        return Stream.GetError();
    }

    // In the order the encoder wrote them: X, Y, Z, then W at +0x28.
    float Quantized = 0.0f;
    if (!Stream.GetQuantizedSigned(Quantized, FRpcMarshalStream::kOrientationInvScale)) {
        return Stream.GetError();
    }
    Wire.OrientXBits = RpcCreateFloatToBits(Quantized);
    if (!Stream.GetQuantizedSigned(Quantized, FRpcMarshalStream::kOrientationInvScale)) {
        return Stream.GetError();
    }
    Wire.OrientYBits = RpcCreateFloatToBits(Quantized);
    if (!Stream.GetQuantizedSigned(Quantized, FRpcMarshalStream::kOrientationInvScale)) {
        return Stream.GetError();
    }
    Wire.OrientZBits = RpcCreateFloatToBits(Quantized);
    if (!Stream.GetQuantizedSigned(Quantized, FRpcMarshalStream::kOrientationInvScale)) {
        return Stream.GetError();
    }
    Wire.OrientWBits = RpcCreateFloatToBits(Quantized);

    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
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

unsigned int FPacket_FLPACKET_SERVER_CREATEMINE::Encode(unsigned char** BufferHolder,
                                                        unsigned int Capacity,
                                                        unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));   // FUN_06da1380
    Stream.PutDword(Wire.ObjId);
    Stream.PutWord(Archetype::LargeIDToSmallID(Wire.ArchetypeNickname));     // / 06da9689
    Stream.PutDword(Wire.OwnerId);
    Stream.PutWord(Wire.SubObjId);
    // payload+0x20..+0x2b -- not payload+0x10, which travels later and only in SP.
    Stream.PutBytes(&Wire.PosXBits, 12);
    if (SinglePlayer()) {                                             // 06da9745 / 06da974d
        Stream.PutBytes(&Wire.OrientWBits, 16);                        // FUN_06d8f4f0
        Stream.PutBytes(&Wire.VelXBits, 12);                        // FUN_06d8f510
        Stream.PutBytes(&Wire.AngVelXBits, 12);                        // FUN_06d8f510
    }

    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_CREATEMINE::Decode(const unsigned char* Buffer,
                                                        unsigned int Size, unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    // 06da98fc FUN_06da13c0 -- consumes nothing.

    unsigned int Scratch = 0;
    unsigned short Small16 = 0;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.ObjId = Scratch;
    if (!Stream.GetWord(Small16)) { return Stream.GetError(); }
    Wire.ArchetypeNickname = Archetype::SmallIDToLargeID(Small16);           // / 06da9974
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.OwnerId = Scratch;
    if (!Stream.GetWord(Small16)) { return Stream.GetError(); }
    Wire.SubObjId = Small16;
    if (!Stream.GetBytes(&Wire.PosXBits, 12)) {                     // 06da99f4
        return Stream.GetError();
    }
    if (SinglePlayer()) {                                             // 06da99fe / 06da9a06
        if (!Stream.GetBytes(&Wire.OrientWBits, 16)) {                 // 06da9a34
            return Stream.GetError();
        }
        if (!Stream.GetBytes(&Wire.VelXBits, 12)) {                 // 06da9a66
            return Stream.GetError();
        }
        if (!Stream.GetBytes(&Wire.AngVelXBits, 12)) {                 // 06da9a98
            return Stream.GetError();
        }
    }
    Wire.OwnerPlayer = 0;

    // 06da9ab2 FUN_06da13c0 -- consumes nothing.
    if (Stream.Failed()) {
        return Stream.GetError();                                     // LAB_06da9b14
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_CREATECOUNTER::Encode(unsigned char** BufferHolder,
                                                           unsigned int Capacity,
                                                           unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));   // FUN_06da1380
    Stream.PutDword(Wire.ArchetypeNickname);
    Stream.PutDword(Wire.ObjId);
    Stream.PutDword(Wire.OwnerPlayer);
    Stream.PutDword(Wire.OwnerId);
    Stream.PutWord(Wire.SubObjId);
    Stream.PutBytes(&Wire.OrientWBits, 16);                            // FUN_06d8f4f0
    Stream.PutBytes(&Wire.PosXBits, 12);                            // FUN_06d8f510
    Stream.PutBytes(&Wire.VelXBits, 12);                            // FUN_06d8f510
    Stream.PutBytes(&Wire.AngVelXBits, 12);                            // FUN_06d8f510

    // 06da9dce FUN_06da13c0 -- emits nothing.
    if (Stream.Failed()) {
        return Stream.GetError();                                     // LAB_06da9e28
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_CREATECOUNTER::Decode(const unsigned char* Buffer,
                                                           unsigned int Size,
                                                           unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    // 06da9e6c FUN_06da13c0 -- consumes nothing.

    unsigned int Scratch = 0;
    unsigned short Small16 = 0;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.ArchetypeNickname = Scratch;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.ObjId = Scratch;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.OwnerPlayer = Scratch;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.OwnerId = Scratch;
    if (!Stream.GetWord(Small16)) { return Stream.GetError(); }
    Wire.SubObjId = Small16;
    if (!Stream.GetBytes(&Wire.OrientWBits, 16)) {                     // 06da9f81
        return Stream.GetError();
    }
    if (!Stream.GetBytes(&Wire.PosXBits, 12)) {                     // 06da9fb3
        return Stream.GetError();
    }
    if (!Stream.GetBytes(&Wire.VelXBits, 12)) {                     // 06da9fe5
        return Stream.GetError();
    }
    if (!Stream.GetBytes(&Wire.AngVelXBits, 12)) {                     // 06daa013
        return Stream.GetError();
    }

    // 06daa026 FUN_06da13c0 -- consumes nothing.
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());         // onwards
    return 0;
}

// ===========================================================================
// ch2 0x2e FLPACKET_SERVER_SETADDITEM -- Encode LAB_06d96f90, Decode LAB_06d97210
//
// Constructor FUN_06d9c440, vtable 06db3ee4, header 0x2002e. Registry 0x40, payload 0x20
// (the ctor's byte store to payload+0x19 confirms bMission's width).
//
// Wire order, neither struct nor argument order; the decoder is the strict inverse:
//     PutDword(ArchId)          payload+0x00
//     PutDword(Id)              payload+0x10
//     PutDword(Count)           payload+0x04
//     PutFloat(Health)          payload+0x14   raw bytes, not quantized
//     PutByte (bEquipped)       payload+0x18
//     PutByte (bMission)        payload+0x19
//     PutDword(AddResult)       payload+0x0c
//     PutDword(HardpointSize)   payload+0x08   strlen + 1
//     the hardpoint bytes, only when HardpointSize != 0
//
// Retail quirks reproduced:
//   * the decoder allocates before the bounds check, so a truncated packet leaves the
//     block for the packet's destructor (as FUN_06da1620);
//   * it does not free a previous Hardpoint first (SENDCOMM's decoder does), so a packet
//     decoded twice leaks the first buffer (docs/re/packet_format_quirks.md).
// ===========================================================================

unsigned int FPacket_FLPACKET_SERVER_SETADDITEM::Encode(unsigned char** BufferHolder,
                                                        unsigned int Capacity,
                                                        unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));   // FUN_06da1380
    Stream.PutDword(Wire.ArchId);
    Stream.PutDword(Wire.Id);
    Stream.PutDword((unsigned int)Wire.Count);
    Stream.PutFloat(Wire.Health);
    Stream.PutByte(Wire.bEquipped);
    Stream.PutByte(Wire.bMission);
    Stream.PutDword(Wire.AddResult);
    Stream.PutDword(Wire.HardpointSize);
    if (Wire.HardpointSize != 0) {                                    // 06d9714f / 06d97154
        Stream.PutBytes(Wire.Hardpoint, Wire.HardpointSize);
    }

    // 06d971ad FUN_06da13c0 -- emits nothing.
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_SETADDITEM::Decode(const unsigned char* Buffer,
                                                        unsigned int Size, unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    // 06d9723a FUN_06da13c0 -- consumes nothing.

    unsigned int Scratch = 0;
    unsigned char Small8 = 0;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.ArchId = Scratch;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.Id = Scratch;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.Count = (int)Scratch;
    if (!Stream.GetFloat(Wire.Health)) { return Stream.GetError(); }  // 06d972f6
    if (!Stream.GetByte(Small8)) { return Stream.GetError(); }
    Wire.bEquipped = Small8;
    if (!Stream.GetByte(Small8)) { return Stream.GetError(); }
    Wire.bMission = Small8;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.AddResult = Scratch;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.HardpointSize = Scratch;
    if (Wire.HardpointSize != 0) {                                    // 06d97390 / 06d97395
        // Allocated before the bounds check, exactly as retail does; the pointer is
        // stored whether or not the copy then fits.
        char* Block = static_cast<char*>(
            ::operator new(Wire.HardpointSize, std::nothrow));        // bare
        Wire.Hardpoint = Block;
        if (!Stream.GetBytes(Wire.Hardpoint, Wire.HardpointSize)) {   // 06d973c7..06d973e1
            return Stream.GetError();
        }
    }

    // 06d973f8 FUN_06da13c0 -- consumes nothing.
    if (Stream.Failed()) {
        return Stream.GetError();                                     // LAB_06d9745a
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());         // onwards
    return 0;
}

// ===========================================================================
// ch2 0x35 FLPACKET_SERVER_SETMISSIONOBJECTIVES -- Encode LAB_06d8fc90,
//                                                  Decode FUN_06d8ffd0
//
// Constructor FUN_06d9da40, vtable 06db3c90, header 0x20035. Registry 0x48, payload 0x28.
// The constructor builds the objective list's dummy itself (0xc-byte nodes, header at
// payload+0x1c = {allocator byte, Head, Size}); the allocator byte is copied from an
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
// Decode (FUN_06d8ffd0): RpcGetSizedBlock (FUN_06da1620) three times; each record is
// operator new(0xc) with +0x04/+0x08 zeroed and byte 0 from the wire, pushed before the
// sentinel. Only the list's own Size is bumped; the payload Count comes off the wire.
// ===========================================================================

unsigned int FPacket_FLPACKET_SERVER_SETMISSIONOBJECTIVES::Encode(unsigned char** BufferHolder,
                                                                  unsigned int Capacity,
                                                                  unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));   // FUN_06da1380
    Stream.PutDword(Wire.MissionId);
    Stream.PutDword(Wire.Count);
    Stream.PutDword(Wire.MissionType);
    RpcPutSizedBlock(Stream, Wire.TextASize, Wire.TextABuffer);       // / 06d8fdcc
    RpcPutSizedBlock(Stream, Wire.TextBSize, Wire.TextBBuffer);       // / 06d8fe62

    // The sentinel is dereferenced untested: count and list size move together
    // (FUN_06d8fc10), so a non-zero count means the list was built.
    if (Wire.Count != 0) {
        const FRpcMissionObjectiveNode* Sentinel = Wire.Objectives.Head;
        for (const FRpcMissionObjectiveNode* Node = Sentinel->Next;
             Node != Sentinel && !Stream.Failed(); Node = Node->Next) {
            // The value is used untested.
            const FRpcMissionObjectiveRecord* Record = Node->Value;
            Stream.PutByte(Record->State);
            RpcPutSizedBlock(Stream, Record->TextSize, Record->TextBuffer);
        }
    }

    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_SETMISSIONOBJECTIVES::Decode(const unsigned char* Buffer,
                                                                  unsigned int Size,
                                                                  unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    // 06d8fffb FUN_06da13c0 -- consumes nothing.

    unsigned int Scratch = 0;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.MissionId = Scratch;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.Count = Scratch;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.MissionType = Scratch;
    if (!RpcGetSizedBlock(Stream, Wire.TextASize, Wire.TextABuffer)) {
        return Stream.GetError();                                     // FUN_06da1620
    }
    if (!RpcGetSizedBlock(Stream, Wire.TextBSize, Wire.TextBBuffer)) {
        return Stream.GetError();                                     // FUN_06da1620
    }

    for (unsigned int Index = 0; Index < Wire.Count; ++Index) {       // 06d900a9 / 06d9015f
        FRpcMissionObjectiveRecord* Record =
            static_cast<FRpcMissionObjectiveRecord*>(
                ::operator new(sizeof(FRpcMissionObjectiveRecord), std::nothrow));
                                                                      // 06d900c0 PUSH 0xc
        // The null test skips only the zeroing; the reads below store through the result
        // either way. Bytes 0..3 are uninitialised heap in retail; zeroed here.
        if (Record != nullptr) {
            Record->State = 0;
            Record->Pad_0x01[0] = 0;
            Record->Pad_0x01[1] = 0;
            Record->Pad_0x01[2] = 0;
            Record->TextSize = 0;
            Record->TextBuffer = nullptr;
        }

        // Retail quirk: both error exits abandon the unlinked record (and any text block
        // already allocated) without freeing it; reproduced.
        unsigned char Small8 = 0;
        if (!Stream.GetByte(Small8)) {                                // 06d900e0 / 06d90101
            return Stream.GetError();
        }
        Record->State = Small8;
        if (!RpcGetSizedBlock(Stream, Record->TextSize, Record->TextBuffer)) {
            return Stream.GetError();
        }
        // Insert before the sentinel, then bump the list's Size.
        Wire.Objectives.PushBack(Record);
    }

    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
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
//     dword  payload+0x00  SourceId
//     dword  payload+0x04  ObjectId
//     dword  payload+0x08  FuseId
//     word   payload+0x0c  SubObjId (ctor seeds COMMON.DLL SUBOBJ_ID_NONE)
//     float  payload+0x10  AtT
//     float  payload+0x14  Lifetime (ctor seeds -1.0f)
//     byte   payload+0x18  bLit
// 0x1c == 0x3c - 0x20, the registry size.
//
// The two floats go out through FLD/FSTP and come back as plain dwords, no FMUL: four raw
// bytes both ways, so PutDword is faithful.
//
// In single player packets are queued by pointer and neither slot is called.
// ===========================================================================

// 0x06dac3c0 / 0x06dac5c0 -- ch2 0x41 BURNFUSE, seven flat fields. In rpc_wire_ch2.cpp.
unsigned int FPacket_FLPACKET_SERVER_BURNFUSE::Encode(unsigned char** BufferHolder,
                                                      unsigned int Capacity,
                                                      unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));   // FUN_06da1380
    if (!Stream.PutDword(Wire.SourceId)) {
        return FRpcMarshalStream::kEncodeOverflow;
    }
    if (!Stream.PutDword(Wire.ObjectId)) {
        return FRpcMarshalStream::kEncodeOverflow;
    }
    if (!Stream.PutDword(Wire.FuseId)) {
        return FRpcMarshalStream::kEncodeOverflow;
    }
    if (!Stream.PutWord(Wire.SubObjId)) {
        return FRpcMarshalStream::kEncodeOverflow;
    }
    if (!Stream.PutDword(Wire.AtTBits)) {                       // FLD/FSTP in retail
        return FRpcMarshalStream::kEncodeOverflow;
    }
    if (!Stream.PutDword(Wire.LifetimeBits)) {                       // FLD/FSTP in retail
        return FRpcMarshalStream::kEncodeOverflow;
    }
    if (!Stream.PutByte(Wire.bLit)) {
        return FRpcMarshalStream::kEncodeOverflow;
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_BURNFUSE::Decode(const unsigned char* Buffer,
                                                      unsigned int Size, unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);

    if (!Stream.GetDword(Wire.SourceId)) {
        return Stream.GetError();
    }
    if (!Stream.GetDword(Wire.ObjectId)) {
        return Stream.GetError();
    }
    if (!Stream.GetDword(Wire.FuseId)) {
        return Stream.GetError();
    }
    if (!Stream.GetWord(Wire.SubObjId)) {
        return Stream.GetError();
    }
    if (!Stream.GetDword(Wire.AtTBits)) {
        return Stream.GetError();
    }
    if (!Stream.GetDword(Wire.LifetimeBits)) {
        return Stream.GetError();
    }
    if (!Stream.GetByte(Wire.bLit)) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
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
unsigned int FPacket_FLPACKET_SERVER_LAUNCH::Encode(unsigned char** BufferHolder,
                                                    unsigned int Capacity, unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));
    Stream.PutDword(Wire.ShipId);
    Stream.PutDword(Wire.LaunchObjId);
    Stream.PutDword(Wire.LaunchPosIndex);
    Stream.PutFloat(Wire.Position.x);                                     // /06daac6e
    Stream.PutFloat(Wire.Position.y);
    Stream.PutFloat(Wire.Position.z);
    Stream.PutFloat(Wire.Orientation.w);                                  // /06daaccc
    Stream.PutFloat(Wire.Orientation.x);
    Stream.PutFloat(Wire.Orientation.y);
    Stream.PutFloat(Wire.Orientation.z);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_LAUNCH::Decode(const unsigned char* Buffer, unsigned int Size,
                                                    unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    Stream.GetDword(Wire.ShipId);
    Stream.GetDword(Wire.LaunchObjId);
    Stream.GetDword(Wire.LaunchPosIndex);
    // The aggregates are copied in dword by dword.
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Position.x));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Position.y));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Position.z));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Orientation.w));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Orientation.x));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Orientation.y));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Orientation.z));
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x22 FLPACKET_SERVER_SYSTEM_SWITCH_IN -- LAB_06da9260 (190) / LAB_06da9430 (143).
// The same shape as LAUNCH minus one leading dword.
// ===========================================================================
unsigned int FPacket_FLPACKET_SERVER_SYSTEM_SWITCH_IN::Encode(unsigned char** BufferHolder,
                                                              unsigned int Capacity,
                                                              unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));
    Stream.PutDword(Wire.ShipId);
    Stream.PutDword(Wire.JumpObjTypeBits);
    Stream.PutFloat(Wire.Position.x);                                     // /06da935c
    Stream.PutFloat(Wire.Position.y);
    Stream.PutFloat(Wire.Position.z);
    Stream.PutFloat(Wire.Orientation.w);                                  // /06da93ba
    Stream.PutFloat(Wire.Orientation.x);
    Stream.PutFloat(Wire.Orientation.y);
    Stream.PutFloat(Wire.Orientation.z);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_SYSTEM_SWITCH_IN::Decode(const unsigned char* Buffer,
                                                              unsigned int Size,
                                                              unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    Stream.GetDword(Wire.ShipId);
    Stream.GetDword(Wire.JumpObjTypeBits);
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Position.x));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Position.y));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Position.z));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Orientation.w));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Orientation.x));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Orientation.y));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Orientation.z));
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x2b FLPACKET_SERVER_SETGROUPFEELINGS -- LAB_06d91890 (180) / LAB_06d91a40 (223).
//
// The vtable is 06db3d30 (the constructor's second store), not the intermediate base
// 06db4fbc it writes first.
//
// Retail bug, reproduced: the encoder never writes the relation count its own decoder
// reads. It emits NameSize, the name bytes (skipped when NameSize == 0) and, if the list's
// low size word is non-zero, each element's Feeling then GroupId -- but no count. The
// decoder reads a word count after the name. The decoder's bounds checks stop a bogus
// count; "fixing" it would put bytes on the wire retail does not
// (docs/re/packet_format_quirks.md).
// ===========================================================================
unsigned int FPacket_FLPACKET_SERVER_SETGROUPFEELINGS::Encode(unsigned char** BufferHolder,
                                                              unsigned int Capacity,
                                                              unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));
    if (!Stream.PutDword(Wire.NameSize)) {                                // 06d91903
        return Stream.GetError();
    }
    if (Wire.NameSize != 0) {                                             // 06d91912
        if (!Stream.PutBytes(Wire.Name, Wire.NameSize)) {                  // 06d91949
            return Stream.GetError();
        }
    }
    // Only the low word of the size is tested, so a list of exactly 0x10000 elements is
    // treated as empty. Kept. The dummy is dereferenced untested.
    if ((unsigned short)(Wire.Relations.Size & 0xffffu) != 0) {
        for (const FRpcRelationNode* Node = Wire.Relations.Head->Next;
             Node != Wire.Relations.Head && !Stream.Failed(); Node = Node->Next) {
            const FRpcRelation* Relation = Node->Value;
            if (Relation == nullptr) {
                continue;
            }
            Stream.PutDword(Relation->FeelingBits);                        // FLD/FSTP
            Stream.PutDword(Relation->GroupId);
        }
    }
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_SETGROUPFEELINGS::Decode(const unsigned char* Buffer,
                                                              unsigned int Size,
                                                              unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    if (!Stream.GetDword(Wire.NameSize)) {                                // 06d91aba
        return Stream.GetError();
    }
    // Unconditional bare operator new, before the byte run's check.
    Wire.Name = static_cast<char*>(
        ::operator new(Wire.NameSize, std::nothrow));
    if (!Stream.GetBytes(Wire.Name, Wire.NameSize)) {                     // 06d91afe
        return Stream.GetError();
    }
    unsigned short Count = 0;
    if (!Stream.GetWord(Count)) {                                         // 06d91b3b
        return Stream.GetError();
    }
    for (unsigned short Index = 0; Index < Count; ++Index) {              // 06d91b4a
        // Retail quirk: operator new(8) before the two reads; a failed bounds check leaks
        // the element.
        FRpcRelation* Relation = static_cast<FRpcRelation*>(
            ::operator new(sizeof(FRpcRelation), std::nothrow));
        if (!Stream.GetDword(Relation->FeelingBits)) {                     // 06d91b86
            return Stream.GetError();
        }
        if (!Stream.GetDword(Relation->GroupId)) {                     // 06d91bae
            return Stream.GetError();
        }
        // operator new(0xc) node; bumps the size at packet+0x30.
        Wire.Relations.Link(Relation);
    }
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x32 FLPACKET_SERVER_REQUESTSPACESCRIPT -- LAB_06d986e0 (148) / LAB_06d98850 (136).
//
// { dword ObjectId, dword NameSize, NameSize bytes }. Position and camera mode
// (payload+0x08..+0x14) never reach the wire.
//
// Retail bug, reproduced: the decoder copies into Name (packet+0x38) without allocating
// it, and the constructor zeroes it -- on a fresh packet a copy to address zero. Retail
// gets away with it because this codec never runs in single player.
// ===========================================================================
unsigned int FPacket_FLPACKET_SERVER_REQUESTSPACESCRIPT::Encode(unsigned char** BufferHolder,
                                                                unsigned int Capacity,
                                                                unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));
    Stream.PutDword(Wire.ObjectId);
    if (!Stream.PutDword(Wire.NameSize)) {                                // 06d98787
        return Stream.GetError();
    }
    if (Wire.NameSize != 0) {                                             // 06d98796 JBE
        if (!Stream.PutBytes(Wire.Name, Wire.NameSize)) {                  // 06d987d4
            return Stream.GetError();
        }
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_REQUESTSPACESCRIPT::Decode(const unsigned char* Buffer,
                                                                unsigned int Size,
                                                                unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    Stream.GetDword(Wire.ObjectId);
    if (!Stream.GetDword(Wire.NameSize)) {                                // 06d988ea
        return Stream.GetError();
    }
    if (Wire.NameSize != 0) {                                             // 06d988ed
        // Bounds check, then an untested copy into packet+0x38: GetBytes.
        if (!Stream.GetBytes(Wire.Name, Wire.NameSize)) {
            return Stream.GetError();
        }
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x34 FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE -- LAB_06dab4b0 (150) /
// LAB_06dab630 (110).
//
// { dword, dword, dword TextSize, TextSize bytes }; the decoder reads the contiguous
// {TextSize, TextBuffer} pair at payload+0x08 with FUN_06da1620.
// ===========================================================================
unsigned int FPacket_FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE::Encode(unsigned char** BufferHolder,
                                                                     unsigned int Capacity,
                                                                     unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));
    Stream.PutDword(Wire.MissionId);
    Stream.PutDword(Wire.State);
    if (!RpcPutSizedBlock(Stream, Wire.TextSize, Wire.TextBuffer)) {      // 06dab572/06dab5af
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE::Decode(const unsigned char* Buffer,
                                                                     unsigned int Size,
                                                                     unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    Stream.GetDword(Wire.MissionId);
    Stream.GetDword(Wire.State);
    if (!RpcGetSizedBlock(Stream, Wire.TextSize, Wire.TextBuffer)) {      // 06dab6d0
        return Stream.Failed() ? Stream.GetError()
                               : FRpcMarshalStream::kDecodeOverrun;
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x4b FLPACKET_SERVER_SET_CAMERA -- LAB_06dab780 (190) / LAB_06dab960 (141).
// Vector, Quaternion, float, float -- no leading scalars.
// ===========================================================================
unsigned int FPacket_FLPACKET_SERVER_SET_CAMERA::Encode(unsigned char** BufferHolder,
                                                        unsigned int Capacity,
                                                        unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));
    Stream.PutDword(*reinterpret_cast<const unsigned int*>(&Wire.Position.x));   // /06dab81a
    Stream.PutDword(*reinterpret_cast<const unsigned int*>(&Wire.Position.y));
    Stream.PutDword(*reinterpret_cast<const unsigned int*>(&Wire.Position.z));
    Stream.PutDword(*reinterpret_cast<const unsigned int*>(&Wire.Orient.w));     // /06dab878
    Stream.PutDword(*reinterpret_cast<const unsigned int*>(&Wire.Orient.x));
    Stream.PutDword(*reinterpret_cast<const unsigned int*>(&Wire.Orient.y));
    Stream.PutDword(*reinterpret_cast<const unsigned int*>(&Wire.Orient.z));
    // These two go through the x87 stack; the seven above are plain dword moves.
    Stream.PutFloat(Wire.Fov);
    Stream.PutFloat(Wire.Aspect);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_SET_CAMERA::Decode(const unsigned char* Buffer,
                                                        unsigned int Size, unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Position.x));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Position.y));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Position.z));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Orient.w));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Orient.x));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Orient.y));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Orient.z));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Fov));
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Aspect));
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x4d FLPACKET_SERVER_LOADHINT -- LAB_06d90a50 (134) / LAB_06d90ba0 (140).
//
// { dword Size, dword Kind, Size bytes } -- not the FUN_06da1620 pair: the block follows
// both scalars. The decoder allocates by the size read first.
// ===========================================================================
unsigned int FPacket_FLPACKET_SERVER_LOADHINT::Encode(unsigned char** BufferHolder,
                                                      unsigned int Capacity,
                                                      unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));
    Stream.PutDword(Wire.Size);
    if (!Stream.PutDword(Wire.Kind)) {                                    // 06d90ae8
        return Stream.GetError();
    }
    // No zero-length guard on either side of this type.
    if (!Stream.PutBytes(Wire.Buffer, Wire.Size)) {                        // 06d90b25
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_LOADHINT::Decode(const unsigned char* Buffer,
                                                      unsigned int Size, unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    Stream.GetDword(Wire.Size);
    if (!Stream.GetDword(Wire.Kind)) {                                    // 06d90c3c
        return Stream.GetError();
    }
    // Unconditional, before the run's own bounds check.
    Wire.Buffer = ::operator new(Wire.Size, std::nothrow);                // bare
    if (!Stream.GetBytes(Wire.Buffer, Wire.Size)) {                       // 06d90c7f
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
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
unsigned int FPacket_FLPACKET_SERVER_SETDIRECTIVE::Encode(unsigned char** BufferHolder,
                                                          unsigned int Capacity,
                                                          unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));
    // The four runs add up to exactly 0x94.
    Stream.PutBytes(&Wire.DirectiveKind, 0x09u);                          // wire+0x00..0x08
    Stream.PutGap(0x03u);                                                 // wire+0x09..0x0b
    Stream.PutBytes(&Wire.DelaySeconds, 0x85u);                           // wire+0x0c..0x90
    Stream.PutGap(0x03u);                                                 // wire+0x91..0x93
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_SETDIRECTIVE::Decode(const unsigned char* Buffer,
                                                          unsigned int Size,
                                                          unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    Stream.GetBytes(&Wire.DirectiveKind, 0x09u);                          // wire+0x00..0x08
    Stream.GetGap(0x03u);
    Stream.GetBytes(&Wire.DelaySeconds, 0x85u);                           // wire+0x0c..0x90
    Stream.GetGap(0x03u);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x52 FLPACKET_SERVER_PLAYERLIST -- LAB_06d99990 (205) / LAB_06d99b60 (170).
//
// { dword Kind, dword PlayerId, byte bAlreadyPresent, byte N, 2*N bytes } where
//
//     N = (Name == nullptr) ? 0 : (unsigned char)(wcslen(Name) + 1)
//
// with the + 1 applied after truncation to a byte: the terminator is counted, and a name
// of 255 wide characters wraps to N == 0 and travels as no name.
//
// The decoder uses MSVCRT malloc(2*N), untested; ~FPacket_FLPACKET_SERVER_PLAYERLIST frees
// with ::free. When N is zero Name is left as it was.
// ===========================================================================
unsigned int FPacket_FLPACKET_SERVER_PLAYERLIST::Encode(unsigned char** BufferHolder,
                                                        unsigned int Capacity,
                                                        unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));
    Stream.PutDword(Wire.Kind);
    Stream.PutDword(Wire.PlayerId);
    if (!Stream.PutByte(Wire.bAlreadyPresent)) {                               // 06d99a5f
        return Stream.GetError();
    }
    unsigned char Count = 0;
    if (Wire.Name != nullptr) {
        unsigned int Length = 0;
        while (Wire.Name[Length] != 0) {
            ++Length;
        }
        Count = (unsigned char)(((unsigned char)(Length & 0xffu)) + 1u);
    }
    if (!Stream.PutByte(Count)) {                                         // 06d99a9f
        return Stream.GetError();
    }
    if (Count != 0) {
        if (!Stream.PutBytes(Wire.Name, (unsigned int)Count * 2u)) {       // 06d99add
            return Stream.GetError();
        }
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_PLAYERLIST::Decode(const unsigned char* Buffer,
                                                        unsigned int Size, unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    Stream.GetDword(Wire.Kind);
    Stream.GetDword(Wire.PlayerId);
    Stream.GetByte(Wire.bAlreadyPresent);
    unsigned char Count = 0;
    if (!Stream.GetByte(Count)) {                                         // 06d99c39
        return Stream.GetError();
    }
    if (Count != 0) {                                                     // 06d99c40
        const unsigned int Bytes = (unsigned int)Count * 2u;
        // Never tested.
        Wire.Name = static_cast<wchar_t*>(::malloc(Bytes));
        if (!Stream.GetBytes(Wire.Name, Bytes)) {                         // 06d99c87
            return Stream.GetError();
        }
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x55 FLPACKET_SERVER_OBJECTCARGOUPDATE -- LAB_06dad9b0 (207) / LAB_06dadb80 (166).
// dword, dword, word, word, float, byte. See the twin note at the head of this file.
// ===========================================================================
unsigned int FPacket_FLPACKET_SERVER_OBJECTCARGOUPDATE::Encode(unsigned char** BufferHolder,
                                                               unsigned int Capacity,
                                                               unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));
    Stream.PutDword(Wire.ObjectId);
    Stream.PutDword(Wire.ArchId);
    Stream.PutWord(Wire.EquipId);
    Stream.PutWord(Wire.Count);
    Stream.PutFloat(Wire.Status);                                         // FLD/FSTP
    Stream.PutByte(Wire.bMission);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_OBJECTCARGOUPDATE::Decode(const unsigned char* Buffer,
                                                               unsigned int Size,
                                                               unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    Stream.GetDword(Wire.ObjectId);
    Stream.GetDword(Wire.ArchId);
    Stream.GetWord(Wire.EquipId);
    Stream.GetWord(Wire.Count);
    // Read back as a plain dword, not through the x87 stack.
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Status));
    Stream.GetByte(Wire.bMission);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x57 FLPACKET_SERVER_SET_MUSIC -- LAB_06dadd60 (207) / LAB_06dadf30 (166).
// dword, dword, dword, dword, byte, float. Not the same list as ch2 0x55.
// ===========================================================================
unsigned int FPacket_FLPACKET_SERVER_SET_MUSIC::Encode(unsigned char** BufferHolder,
                                                       unsigned int Capacity,
                                                       unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));
    Stream.PutDword(Wire.SpaceMusic);
    Stream.PutDword(Wire.DangerMusic);
    Stream.PutDword(Wire.BattleMusic);
    Stream.PutDword(Wire.OverrideMusic);
    Stream.PutByte(Wire.bNoLoop);
    Stream.PutFloat(Wire.Fade);                                     // FLD/FSTP
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_SET_MUSIC::Decode(const unsigned char* Buffer,
                                                       unsigned int Size, unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    Stream.GetDword(Wire.SpaceMusic);
    Stream.GetDword(Wire.DangerMusic);
    Stream.GetDword(Wire.BattleMusic);
    Stream.GetDword(Wire.OverrideMusic);
    Stream.GetByte(Wire.bNoLoop);
    Stream.GetDword(*reinterpret_cast<unsigned int*>(&Wire.Fade));
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// ===========================================================================
// ch2 0x05 FLPACKET_SERVER_DAMAGEOBJECT -- LAB_06d90480 / LAB_06d906c0, the slots of vtable
// 06db3cb0 (ctor FUN_06d9c8d0, routing header 0x20005, dtor FUN_06d909b0).
//
// Payload: +0x00 ObjectId, then a DamageList in place at +0x04 (allocator byte, dummy at
// +0x08, Size +0x0c, bDestroyed +0x10, Cause +0x14, InflictorId +0x18, InflictorOwner +0x1c).
//
// Wire layout -- THE ORDER IS NOT THE STRUCT ORDER; the list's count travels FOURTH:
//     dword  payload+0x00  ObjectId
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
unsigned int FPacket_FLPACKET_SERVER_DAMAGEOBJECT::Encode(unsigned char** BufferHolder,
                                                          unsigned int Capacity,
                                                          unsigned int* OutLength) {
    const DamageList& Damage = Wire.Damage;

    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));
    if (!Stream.PutDword(Wire.ObjectId)) {
        return FRpcMarshalStream::kEncodeOverflow;
    }
    // DamageList+0x0c, moved as a byte.
    if (!Stream.PutByte(Damage.bDestroyed ? 1u : 0u)) {
        return FRpcMarshalStream::kEncodeOverflow;
    }
    if (!Stream.PutDword(static_cast<unsigned int>(Damage.Cause))) {
        return FRpcMarshalStream::kEncodeOverflow;
    }
    if (!Stream.PutDword(Damage.InflictorId)) {
        return FRpcMarshalStream::kEncodeOverflow;
    }
    // Only the LOW WORD of the list's size.
    const unsigned int Count = static_cast<unsigned int>(Damage.Entries.size());
    if (!Stream.PutWord((unsigned short)(Count & 0xffffu))) {
        return FRpcMarshalStream::kEncodeOverflow;
    }
    // The list the packet ctor built, walked untested.
    for (std::list<DamageEntry>::const_iterator It = Damage.Entries.begin();
         It != Damage.Entries.end(); ++It) {
        if (!Stream.PutWord(It->SubObjId)) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
        // The low byte of the fate.
        if (!Stream.PutByte((unsigned char)(static_cast<unsigned int>(It->Fate) & 0xffu))) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
        if (!Stream.PutFloat(It->HitPts)) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_SERVER_DAMAGEOBJECT::Decode(const unsigned char* Buffer,
                                                          unsigned int Size,
                                                          unsigned int* OutLength) {
    DamageList& Damage = Wire.Damage;

    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);

    if (!Stream.GetDword(Wire.ObjectId)) {
        return Stream.GetError();
    }
    unsigned char Destroyed = 0;
    if (!Stream.GetByte(Destroyed)) {
        return Stream.GetError();
    }
    Damage.bDestroyed = (Destroyed != 0);
    unsigned int Cause = 0;
    if (!Stream.GetDword(Cause)) {
        return Stream.GetError();
    }
    Damage.Cause = static_cast<DamageCause>(Cause);
    if (!Stream.GetDword(Damage.InflictorId)) {
        return Stream.GetError();
    }
    unsigned short Count = 0;
    if (!Stream.GetWord(Count)) {
        return Stream.GetError();
    }
    for (unsigned int Index = 0; Index < (unsigned int)Count; ++Index) {
        // Retail seeds the temporary with SUBOBJ_ID_NONE, -1.0f and 0; all three are
        // overwritten below.
        DamageEntry Entry;
        if (!Stream.GetWord(Entry.SubObjId)) {
            return Stream.GetError();
        }
        unsigned char Fate = 0;
        if (!Stream.GetByte(Fate)) {
            return Stream.GetError();
        }
        Entry.Fate = static_cast<DamageEntry::SubObjFate>(Fate);
        if (!Stream.GetFloat(Entry.HitPts)) {
            return Stream.GetError();
        }
        // The node is made only AFTER all three fields are in hand; the list is APPENDED to
        // and its size (the port's DamageList::Count) incremented per element.
        Damage.Entries.push_back(Entry);
        ++Damage.Count;
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}
