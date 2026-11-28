// Encode and Decode slots (vtable +0x04 and +0x08) of the channel-2 CHARACTERINFO packet, with
// the string and id-block helpers they use.
//
// Retail: rpclocal.dll, the codec slots of the packet class FLPACKET_SERVER_CHARACTERINFO.

#include "rpc_containers.h"
#include "rpc_payloads.h"

// Retail imports COMMON.DLL EquipDesc::is_internal (.rdata:06db30d8) and ::make_internal
// (.rdata:06db3070) and uses them as the hardpoint gate on both sides of the wire.
#include "common_goods.h"
// The CREATESHIP / CREATESOLAR codec's other COMMON imports (IAT slots from the call bytes):
// [06db3108] Archetype::LargeIDToSmallID, [06db3000] SmallIDToLargeID, [06db3110]
// GetArchMaxHitPts, [06db305c] SinglePlayer, and the data import [06db3100] SUBOBJ_ID_NONE
// (the slot holds the ADDRESS of the ushort).
#include "common_misc.h"
#include "rpc_packet_classes.h"

#include <cstddef>
#include <cstring>
#include <map>
#include <new>
#include <string>
#include "rpc_containers_internal.h"

// ===========================================================================
// ch2 0x03 CHARACTERINFO -- the wire codec, packet vtable slots +0x04 / +0x08.
//
// Retail LAB_06d949d0 (encode) and FUN_06d934d0 (decode). Both walk the payload with the
// FRpcMarshalStream idiom (Cursor += Width; if (Cursor > Limit) Error = code; if (Error) bail;
// access; Ptr += Width). Error is sticky; 0x16 out, 0x17 back.
//
// FIELD ORDER, which is NOT the struct's order; the decoder mirrors it exactly:
//
//   header    u16   FUN_06da1380, cursor starts at 2
//   count     u8    (byte)Records.Size, read from packet+0x2c
//   per record, walking packet+0x28's dummy-node ring:
//     NameLen u16 + NameLen bytes of the CHARACTER_ID at rec+0x000
//     u8    rec+0x200
//     u8    rec+0x201
//     u16   TextA length in CHARACTERS + 2*length bytes
//     u16   TextB length in CHARACTERS + 2*length bytes
//     u32   rec+0x224, +0x22c, +0x228  (note the 22c/228 SWAP)
//     u32   rec+0x230, +0x234, +0x238, +0x23c, +0x240, +0x244
//     u32   rec+0x248, +0x24c, +0x250, +0x254, +0x258, +0x25c
//     BlockA: u8 present; then A+0x04, A+0x00, A+0x08, A+0x0c,
//             A+0x10 = Count, then Count*4 bytes from A+0x14
//     BlockB: the same, from rec+0x278
//     u8    rec+0x260 = the equipment element count
//     per equipment record E (the whole list at *(rec+0x264)):
//       u32 E+0x04, float E+0x08, u32 E+0x00, u16 E+0x0c,
//       u8 E+0x0e, u8 E+0x0f, u16 E+0x10 = byte count,
//       then that many bytes from E+0x14
//     u32   rec+0x270 = the collision list's Size
//     per collision node N (the ring at rec+0x26c):
//       u16 (low half of N.Field_0x00), float N.Field_0x04
//   tail      u32   packet+0x20
//   trailer         FUN_06da13c0, a no-op
//
// The header has no limit test (PutHeaderUnchecked). The name is memcpy'd into the 0x200-byte
// CHARACTER_ID with the full wire length and terminated at rec[NameLen], unbounded, as retail.
// ===========================================================================

// 06d94a92: strlen, bounded here by the buffer retail scans, which is always NUL-terminated.
static unsigned int RpcCharacterIdLength(const CHARACTER_ID& Id) {
    unsigned int Length = 0;
    while (Length < (unsigned int)sizeof(Id.Buffer) && Id.Buffer[Length] != '\0') {
        ++Length;
    }
    return Length;
}

// The id block's five scalars and its array, in the encoder's order.
static void RpcEncodeIdBlock(FRpcMarshalStream& Stream, const FRpcIdArrayBlockWire* Block) {
    if (Block == nullptr) {
        Stream.PutByte(0);
        return;
    }
    Stream.PutByte(1);
    Stream.PutDword(Block->Body);
    Stream.PutDword(Block->Head);
    Stream.PutDword(Block->LeftHand);
    Stream.PutDword(Block->RightHand);
    Stream.PutDword((unsigned int)Block->Count);
    // Count DWORDS as Count*4 bytes from +0x14; no zero test.
    Stream.PutBytes(Block->Ids, (unsigned int)Block->Count * 4u);
}

static bool RpcDecodeIdBlock(FRpcMarshalStream& Stream, FRpcIdArrayBlockWire** Out) {
    *Out = nullptr;
    unsigned char bPresent = 0;
    if (!Stream.GetByte(bPresent)) {
        return false;
    }
    if (bPresent == 0) {
        return true;
    }
    // 06d93be5 new(0x18): the null test only skips the zero stores; a null block is stored and
    // written through, exactly as retail does.
    FRpcIdArrayBlockWire* Block = static_cast<FRpcIdArrayBlockWire*>(
        ::operator new(sizeof(FRpcIdArrayBlockWire), std::nothrow));
    if (Block != nullptr) {
        Block->Ids = nullptr;
        Block->Count = 0;
        Block->RightHand = 0;
        Block->LeftHand = 0;
        Block->Body = 0;
        Block->Head = 0;
    }
    *Out = Block;
    unsigned int Scratch = 0;
    if (!Stream.GetDword(Scratch)) { return false; }
    Block->Body = Scratch;
    if (!Stream.GetDword(Scratch)) { return false; }
    Block->Head = Scratch;
    if (!Stream.GetDword(Scratch)) { return false; }
    Block->LeftHand = Scratch;
    if (!Stream.GetDword(Scratch)) { return false; }
    Block->RightHand = Scratch;
    if (!Stream.GetDword(Scratch)) { return false; }
    Block->Count = (int)Scratch;
    if ((unsigned int)Block->Count != 0) {            // unsigned
        const unsigned int Bytes = (unsigned int)Block->Count << 2;
        // Untested allocation, stored at once; the stream bound is checked only AFTER it.
        Block->Ids = static_cast<unsigned int*>(::operator new(Bytes, std::nothrow));
        if (!Stream.GetBytes(Block->Ids, Bytes)) {
            return false;
        }
    }
    return true;
}

// ===========================================================================
// The ch2 0x03 WIRE CODEC -- packet vtable slots +0x04 and +0x08.
//
// Retail: LAB_06d949d0 (encode) and FUN_06d934d0 (decode), slots +0x04 / +0x08 of
// PTR_FUN_06db3dc4 (CDAPCharacterInfo ctor 0x06d9d54f). Both are __thiscall with THREE
// stack arguments.
//
// The two argument shapes are NOT symmetric, and that asymmetry is retail's:
//   * encode takes a pointer TO the buffer pointer and a plain capacity, like the shared
//     payload-less encoder LAB_06da13d0. Retail never writes the caller's pointer back --
//     the moving cursor lives in packet+0x18.
//   * decode takes the buffer pointer DIRECTLY, and again the capacity.
// Both report the byte count through arg3 and return 0, or FRpcMarshalStream's 0x16 / 0x17.
//
// Encode's count INCLUDES the two header bytes FUN_06da1380 writes; decode's does NOT,
// because its header hook FUN_06da13c0 is a no-op -- the dispatcher has already consumed
// the header.
// ===========================================================================
unsigned int FPacket_FLPACKET_SERVER_CHARACTERINFO::Encode(unsigned char** BufferHolder,
                                                           unsigned int Capacity,
                                                           unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));   // FUN_06da1380

    // The LOW BYTE of the list's Size.
    const unsigned char Count = (unsigned char)(Wire.Records.Size & 0xffu);
    Stream.PutByte(Count);
    // An empty count OR an empty ring skips straight to the tail.
    if (Count != 0 && Wire.Records.Head != nullptr) {
        for (const FRpcCharacterInfoWireNode* Node = Wire.Records.Head->Next;
             Node != Wire.Records.Head && !Stream.Failed(); Node = Node->Next) {
            const FRpcCharacterInfoWireRecord* Record = Node->Value;
            if (Record == nullptr) {
                continue;
            }
            const unsigned int NameLen = RpcCharacterIdLength(Record->Name);
            Stream.PutWord((unsigned short)NameLen);
            Stream.PutBytes(Record->Name.Buffer, NameLen);
            Stream.PutByte(Record->bIsRestart);
            Stream.PutByte(Record->bIsAutoSave);
            // The length is in CHARACTERS and the run is 2*that.
            const unsigned short LenA = (unsigned short)(Record->TextA.size() & 0xffffu);
            Stream.PutWord(LenA);
            Stream.PutBytes(LenA != 0 ? Record->TextA.data() : nullptr,
                            (unsigned int)LenA * 2u);
            const unsigned short LenB = (unsigned short)(Record->TextB.size() & 0xffffu);
            Stream.PutWord(LenB);
            Stream.PutBytes(LenB != 0 ? Record->TextB.data() : nullptr,
                            (unsigned int)LenB * 2u);
            Stream.PutDword(Record->DescripStrId);
            Stream.PutDword(Record->TimestampHigh);
            Stream.PutDword(Record->TimestampLow);
            Stream.PutDword(Record->ShipArchetype);
            Stream.PutDword(Record->Money);
            Stream.PutDword(Record->SystemId);
            Stream.PutDword(Record->BaseId);
            Stream.PutDword(Record->LocationId);
            Stream.PutDword(Record->VoiceId);
            Stream.PutDword(Record->Rank);
            Stream.PutDword(Record->Field_0x24c);
            Stream.PutDword(Record->HullStatusBits);                   // x87 in retail
            Stream.PutDword(Record->NumKills);
            Stream.PutDword(Record->NumMissionFailures);
            Stream.PutDword(Record->NumMissionSuccesses);
            RpcEncodeIdBlock(Stream, Record->BlockA);
            RpcEncodeIdBlock(Stream, Record->BlockB);
            // The stored count byte, then the WHOLE list. Retail trusts the two to agree
            // (FUN_06d955c0 derives the byte from the list's Size); reproduced rather than
            // recomputed.
            Stream.PutByte(Record->EquipmentCount);
            // The header is tested; the dummy and each node's record are not.
            const FRpcEquipWireListHeader* Equip = Record->Equipment.GetList();
            if (Equip != nullptr) {
                for (const FRpcEquipWireNode* Item = Equip->Head->Next;
                     Item != Equip->Head && !Stream.Failed(); Item = Item->Next) {
                    const FRpcEquipWireRecord* E = Item->Value;
                    Stream.PutDword((unsigned int)E->Count);        // E+0x04
                    Stream.PutFloat(E->Status);                     // E+0x08
                    Stream.PutDword(E->ArchId);                     // E+0x00
                    Stream.PutWord(E->Id);                          // E+0x0c
                    Stream.PutByte(E->bEquipped);                   // E+0x0e
                    Stream.PutByte(E->bMission);                  // E+0x0f
                    Stream.PutWord(E->HardpointSize);               // E+0x10
                    // A BYTE count, unlike the two strings above.
                    Stream.PutBytes(E->Hardpoint, E->HardpointSize);
                }
            }
            Stream.PutDword(Record->CollisionGroups.Size);          // rec+0x270
            // The dummy of the record ctor's list (+0x26c), used untested.
            for (const FRpcCollisionGroupNode* Group = Record->CollisionGroups.Head->Next;
                 Group != Record->CollisionGroups.Head && !Stream.Failed();
                 Group = Group->Next) {
                // Only the LOW HALF of the first dword travels, which fits CollisionGroupDesc
                // as { ushort Id; ushort Pad; float Health; } (common_cobject.h).
                Stream.PutWord((unsigned short)(Group->Id & 0xffffu));
                Stream.PutDword(Group->HealthBits);                 // x87 in retail
            }
        }
    }
    Stream.PutDword(Wire.SaveFailureCount);                               // packet+0x20
    // The trailer FUN_06da13c0 emits nothing.
    *OutLength = Stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See FPacketWireStats.
    if (!Stream.Failed()) {
        RpcRecordEncodedPacket(PacketId, Stream.Length());
    }
    return Stream.GetError();
}

unsigned int FPacket_FLPACKET_SERVER_CHARACTERINFO::Decode(const unsigned char* Buffer,
                                                           unsigned int Size,
                                                           unsigned int* OutLength) {
    // The buffer pointer is taken DIRECTLY, and the decoder reads no header.
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);

    unsigned char Count = 0;
    if (!Stream.GetByte(Count)) {
        return Stream.GetError();
    }
    for (unsigned int Index = 0; Index < (unsigned int)Count; ++Index) {
        // new(0x27c): a failed allocation skips the record's whole body -- no bytes are read
        // for it -- and the loop goes on with the next index.
        FRpcCharacterInfoWireRecord* Record = new (std::nothrow) FRpcCharacterInfoWireRecord();
        if (Record == nullptr) {
            continue;
        }
        // The record constructor's std::list at +0x268 (the dummy node).
        Record->CollisionGroups.Init();

        // Every failed read below returns the error at once: the record is not in the packet
        // list yet, and retail neither frees it nor reports a length. The port leaks it the
        // same way.
        unsigned short Length = 0;
        unsigned int Scratch = 0;

        // The length word, then memcpy of the FULL wire length into the 0x200-byte
        // CHARACTER_ID and `rec[len] = 0` -- no bound, like retail.
        if (!Stream.GetWord(Length)) {
            return Stream.GetError();
        }
        char* NameBytes = Record->Name.Buffer;
        if (!Stream.GetBytes(NameBytes, (unsigned int)Length)) {
            return Stream.GetError();
        }
        NameBytes[Length] = '\0';
        if (!Stream.GetByte(Record->bIsRestart)) { return Stream.GetError(); }
        if (!Stream.GetByte(Record->bIsAutoSave)) { return Stream.GetError(); }
        // The CHARACTER count, append(count, ' ') (FUN_06d94420), then 2*count bytes over it.
        if (!Stream.GetWord(Length)) {
            return Stream.GetError();
        }
        Record->TextA.append((size_t)Length, L' ');
        if (!Stream.GetBytes(Length != 0 ? &Record->TextA[0] : nullptr,
                             (unsigned int)Length * 2u)) {
            return Stream.GetError();
        }
        if (!Stream.GetWord(Length)) {
            return Stream.GetError();
        }
        Record->TextB.append((size_t)Length, L' ');
        if (!Stream.GetBytes(Length != 0 ? &Record->TextB[0] : nullptr,
                             (unsigned int)Length * 2u)) {
            return Stream.GetError();
        }
        if (!Stream.GetDword(Record->DescripStrId)) { return Stream.GetError(); }
        if (!Stream.GetDword(Record->TimestampHigh)) { return Stream.GetError(); }
        if (!Stream.GetDword(Record->TimestampLow)) { return Stream.GetError(); }
        if (!Stream.GetDword(Record->ShipArchetype)) { return Stream.GetError(); }
        if (!Stream.GetDword(Record->Money)) { return Stream.GetError(); }
        if (!Stream.GetDword(Record->SystemId)) { return Stream.GetError(); }
        if (!Stream.GetDword(Record->BaseId)) { return Stream.GetError(); }
        if (!Stream.GetDword(Record->LocationId)) { return Stream.GetError(); }
        if (!Stream.GetDword(Record->VoiceId)) { return Stream.GetError(); }
        if (!Stream.GetDword(Record->Rank)) { return Stream.GetError(); }
        if (!Stream.GetDword(Record->Field_0x24c)) { return Stream.GetError(); }
        if (!Stream.GetDword(Record->HullStatusBits)) { return Stream.GetError(); }
        if (!Stream.GetDword(Record->NumKills)) { return Stream.GetError(); }
        if (!Stream.GetDword(Record->NumMissionFailures)) { return Stream.GetError(); }
        if (!Stream.GetDword(Record->NumMissionSuccesses)) { return Stream.GetError(); }
        if (!RpcDecodeIdBlock(Stream, &Record->BlockA)) {
            return Stream.GetError();
        }
        if (!RpcDecodeIdBlock(Stream, &Record->BlockB)) {
            return Stream.GetError();
        }
        if (!Stream.GetByte(Record->EquipmentCount)) {
            return Stream.GetError();
        }
        for (unsigned int i = 0; i < (unsigned int)Record->EquipmentCount; ++i) {
            // A failed allocation skips this element's reads and goes to the next index.
            FRpcEquipWireRecord* E = static_cast<FRpcEquipWireRecord*>(
                ::operator new(sizeof(FRpcEquipWireRecord), std::nothrow));
            if (E == nullptr) {
                continue;
            }
            RpcContainerInitRecord(E);
            if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }   // E+0x04
            E->Count = (int)Scratch;
            if (!Stream.GetFloat(E->Status)) { return Stream.GetError(); } // E+0x08
            if (!Stream.GetDword(E->ArchId)) { return Stream.GetError(); } // E+0x00
            if (!Stream.GetWord(E->Id)) { return Stream.GetError(); }      // E+0x0c
            if (!Stream.GetByte(E->bEquipped)) { return Stream.GetError(); }
            if (!Stream.GetByte(E->bMission)) { return Stream.GetError(); }
            if (!Stream.GetWord(E->HardpointSize)) { return Stream.GetError(); }
            // new(HardpointSize) UNCONDITIONALLY (a zero length gives a zero-byte block),
            // untested, and stored before the stream bound check.
            E->Hardpoint = static_cast<char*>(
                ::operator new((unsigned int)E->HardpointSize, std::nothrow));
            if (!Stream.GetBytes(E->Hardpoint, E->HardpointSize)) {
                return Stream.GetError();
            }
            Record->Equipment.PushBack(E);
        }
        if (!Stream.GetDword(Scratch)) {                             // rec+0x270
            return Stream.GetError();
        }
        for (unsigned int i = 0; i < Scratch; ++i) {
            // The node is spliced in FIRST, its value initialised from the stack pair {count
            // just read, residue}; the residue is overwritten by the dword read (0 here). The
            // word read overwrites only the low half of the first dword, so its high half
            // keeps the count's high half.
            FRpcCollisionGroupNode* Group =
                RpcCollisionGroupListPushBack(&Record->CollisionGroups, Scratch, 0u);
            unsigned short GroupId = 0;
            if (!Stream.GetWord(GroupId)) {
                return Stream.GetError();
            }
            Group->Id = (Group->Id & 0xffff0000u) | (unsigned int)GroupId;
            if (!Stream.GetDword(Group->HealthBits)) {
                return Stream.GetError();
            }
        }
        Wire.Records.PushBack(Record);
    }
    Stream.GetDword(Wire.SaveFailureCount);                               // packet+0x20
    *OutLength = Stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See FPacketWireStats.
    if (!Stream.Failed()) {
        RpcRecordDecodedPacket(PacketId, Stream.Length());
    }
    return Stream.GetError();
}
