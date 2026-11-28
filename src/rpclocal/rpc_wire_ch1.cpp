// Encode and Decode slots (vtable +0x04 and +0x08) of the channel-1 packet types that have
// their own codec: UPDATEOBJECT, the hottest packet in the game, TRACTOROBJECTS, CHATMSG,
// POP_UP_DIALOG, FIREWEAPON and PLAYER_TRADE.
//
// Retail: rpclocal.dll, the codec slots of the packet classes.

#include "rpc_containers.h"
#include "rpc_payloads.h"
#include "rpc_packet_classes.h"

#include <new>

// Slot ownership follows the constructor recipe at the head of rpc_wire_ch2.cpp:
//   ch1 0x01 FLPACKET_COMMON_UPDATEOBJECT, constructor FUN_06d9af10, routing header 0x10001,
//   vtable 06db4378 = { dtor FUN_06d9af50, Encode LAB_06da49e0, Decode FUN_06da4ca0,
//   dump (IServerImpl::GetServerStats) }.
//
// The constructor seeds 1.0f at packet+0x34 and zeroes +0x38..+0x40: the identity
// quaternion W-first, so payload+0x14 is W and +0x18..+0x20 are X, Y, Z.
//
// The hottest packet in the game (one per moving object per tick): the 0x2c-byte payload
// leaves as 26 bytes of body plus the 2 header bytes, the quaternion and Throttle quantised
// to a byte each. Wire order:
//
//     payload+0x00  byte   State
//     payload+0x04  dword  ObjectId
//     payload+0x08  three dwords (FUN_06d8f510) Position
//     payload+0x18  Orientation.x  quantised byte
//     payload+0x1c  Orientation.y  quantised byte
//     payload+0x20  Orientation.z  quantised byte
//     payload+0x14  Orientation.w  quantised byte
//     payload+0x28  Throttle       quantised byte
//     payload+0x24  Timestamp      raw float
//
// The quaternion travels x,y,z,w -- w last -- on both ends (the encoder computes the four
// ftol results in a different order than it writes them; the writes are what count).
//
// Scale 127.0 (DAT_06db3fd8) out, 1/127 (DAT_06db3fe0) back, and all five bytes are read
// back sign-extended: the [-1,+1] tier, not the [0,1] percentage tier.
//
// Timestamp is not quantised: FLD/FSTP out, a plain dword back, no FMUL near it.
//
// Both slots end in the shared byte-statistics tail (see FPacketWireStats). In single
// player packets are queued by pointer and neither slot is called.

// ===========================================================================
// ch1 0x01 FLPACKET_COMMON_UPDATEOBJECT -- Encode LAB_06da49e0, Decode FUN_06da4ca0
// ===========================================================================

// ===========================================================================
// ch1 codec slots transcribed in rpc_wire_ch1.cpp.
// ===========================================================================
unsigned int FPacket_FLPACKET_COMMON_UPDATEOBJECT::Encode(unsigned char** BufferHolder,
                                                          unsigned int Capacity,
                                                          unsigned int* OutLength) {
    // The encoder's buffer argument is a pointer to the buffer pointer.
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));   // FUN_06da1380

    Stream.PutByte(Wire.State);
    Stream.PutDword(Wire.ObjectId);
    Stream.PutBytes(&Wire.Position, 12u);                          // FUN_06d8f510

    Stream.PutQuantized(Wire.Orientation.x, FRpcMarshalStream::kOrientationScale);
    Stream.PutQuantized(Wire.Orientation.y, FRpcMarshalStream::kOrientationScale);
    Stream.PutQuantized(Wire.Orientation.z, FRpcMarshalStream::kOrientationScale);
    Stream.PutQuantized(Wire.Orientation.w, FRpcMarshalStream::kOrientationScale);
    Stream.PutQuantized(Wire.Throttle, FRpcMarshalStream::kOrientationScale);
    Stream.PutFloat(Wire.Timestamp);

    // FUN_06da13c0 (`XOR EAX,EAX ; RET 0xc`) emits nothing.
    if (Stream.Failed()) {
        // Returns 0x16 without writing the out-length.
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_COMMON_UPDATEOBJECT::Decode(const unsigned char* Buffer,
                                                          unsigned int Size,
                                                          unsigned int* OutLength) {
    // The decoder's buffer argument is the buffer pointer itself (no second dereference).
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    // FUN_06da13c0 at the start consumes nothing: the dispatcher already ate the two header
    // bytes, which is why this side's length excludes them.
    if (Stream.Failed()) {
        return Stream.GetError();
    }

    unsigned char Small8 = 0;
    unsigned int Scratch = 0;
    if (!Stream.GetByte(Small8)) { return Stream.GetError(); }
    Wire.State = Small8;
    if (!Stream.GetDword(Scratch)) { return Stream.GetError(); }
    Wire.ObjectId = Scratch;
    if (!Stream.GetBytes(&Wire.Position, 12u)) { return Stream.GetError(); }

    if (!Stream.GetQuantizedSigned(Wire.Orientation.x,
                                   FRpcMarshalStream::kOrientationInvScale)) {
        return Stream.GetError();
    }
    if (!Stream.GetQuantizedSigned(Wire.Orientation.y,
                                   FRpcMarshalStream::kOrientationInvScale)) {
        return Stream.GetError();
    }
    if (!Stream.GetQuantizedSigned(Wire.Orientation.z,
                                   FRpcMarshalStream::kOrientationInvScale)) {
        return Stream.GetError();
    }
    if (!Stream.GetQuantizedSigned(Wire.Orientation.w,
                                   FRpcMarshalStream::kOrientationInvScale)) {
        return Stream.GetError();
    }
    if (!Stream.GetQuantizedSigned(Wire.Throttle,
                                   FRpcMarshalStream::kOrientationInvScale)) {
        return Stream.GetError();
    }
    // A plain dword, no scale.
    if (!Stream.GetFloat(Wire.Timestamp)) { return Stream.GetError(); }

    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// ===========================================================================
// ch1 0x1d FLPACKET_COMMON_TRACTOROBJECTS -- LAB_06da7a00 / LAB_06da7b90
//
// Constructor FUN_06d9bbc0, routing header 0x1001d, vtable 06db44b8 = { dtor FUN_06d9bc00,
// Encode LAB_06da7a00, Decode LAB_06da7b90, IServerImpl::GetServerStats }.
//
// The constructor zeroes the dword at +0x20 and the word at +0x24, copies an uninitialised
// allocator byte to +0x28 (not a field), and zeroes First/Last/End at +0x2c..+0x34:
// { dword, word, pad, { allocator, First, Last, End } }, i.e. FPayloadCommonTractorObjects.
//
// Wire layout:
//     dword ObjectId          packet+0x20
//     word  TractorEquipId    packet+0x24
//     word  Count
//     Count * dword
//
// There is no size field: the count is (Last - First) >> 2 (0 when First is null), but the
// encoder's element loop walks First..Last, not that count.
//
// The decoder's middle is an inlined VC6 std::vector::insert(end, 1, v) with growth to
// Size + max(Size, 1) (RpcRetailVectorAppend, rpc_containers.h, shared with the FIREWEAPON
// decoder; bare operator new). The retail capacity policy is kept because End feeds the
// next encode. The decoder appends: it never clears the vector the packet already holds.
//
// In single player packets are queued by pointer and neither slot is called.
// ===========================================================================

// 0x06da7a00 / 0x06da7b90 -- ch1 0x1d TRACTOROBJECTS: dword, word, word count, then that
// many dwords appended into the payload's own std::vector<unsigned int>.
// 0x06da7a00 -- Encode.
unsigned int FPacket_FLPACKET_COMMON_TRACTOROBJECTS::Encode(unsigned char** BufferHolder,
                                                            unsigned int Capacity,
                                                            unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));   // FUN_06da1380
    if (!Stream.PutDword(Wire.ObjectId)) {
        return FRpcMarshalStream::kEncodeOverflow;
    }
    if (!Stream.PutWord(Wire.TractorEquipId)) {
        return FRpcMarshalStream::kEncodeOverflow;
    }
    const unsigned int Count = Wire.TargetIds.Count();
    if (!Stream.PutWord((unsigned short)(Count & 0xffffu))) {
        return FRpcMarshalStream::kEncodeOverflow;
    }
    // Walks First..Last, not the count just written.
    for (const unsigned int* It = Wire.TargetIds.Begin;
         It != Wire.TargetIds.End; ++It) {
        if (!Stream.PutDword(*It)) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

// 0x06da7b90 -- Decode.
unsigned int FPacket_FLPACKET_COMMON_TRACTOROBJECTS::Decode(const unsigned char* Buffer,
                                                            unsigned int Size,
                                                            unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);

    if (!Stream.GetDword(Wire.ObjectId)) {
        return Stream.GetError();
    }
    if (!Stream.GetWord(Wire.TractorEquipId)) {
        return Stream.GetError();
    }
    unsigned short Count = 0;
    if (!Stream.GetWord(Count)) {
        return Stream.GetError();
    }
    // The zero-extended word is compared signed against zero; 0 skips to the tail.
    for (unsigned int Index = 0; Index < (unsigned int)Count; ++Index) {
        unsigned int Value = 0;
        if (!Stream.GetDword(Value)) {
            return Stream.GetError();
        }
        RpcRetailVectorAppend(Wire.TargetIds, Value);
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// Slot addresses (vtable, Encode and Decode labels) of the types below:
//   ch1 0x05 CHATMSG                 vtable 06db4428  enc LAB_06da6420  dec LAB_06da65d0
//   ch1 0x1b POP_UP_DIALOG           vtable 06db43d8  enc LAB_06da5de0  dec LAB_06da5fe0

// ===========================================================================
// ch1 0x05 FLPACKET_COMMON_CHATMSG -- LAB_06da6420 (174) / LAB_06da65d0 (154).
//
// { dword Size, Size bytes, dword TargetId, dword SenderId } -- the block first, the
// reverse of struct order. Neither side guards the zero-length case (the decoder calls
// operator new(Size) unconditionally): RpcPutSizedBlock / RpcGetSizedBlock.
// ===========================================================================
unsigned int FPacket_FLPACKET_COMMON_CHATMSG::Encode(unsigned char** BufferHolder,
                                                     unsigned int Capacity, unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));
    if (!RpcPutSizedBlock(Stream, Wire.Size, Wire.Buffer)) {              // 06da6495/06da64de
        return Stream.GetError();
    }
    Stream.PutDword(Wire.TargetId);
    Stream.PutDword(Wire.SenderId);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_COMMON_CHATMSG::Decode(const unsigned char* Buffer, unsigned int Size,
                                                     unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    if (!RpcGetSizedBlock(Stream, Wire.Size, Wire.Buffer)) {              // 06da6636/06da6686
        return Stream.Failed() ? Stream.GetError()
                               : FRpcMarshalStream::kDecodeOverrun;
    }
    Stream.GetDword(Wire.TargetId);
    Stream.GetDword(Wire.SenderId);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// ===========================================================================
// ch1 0x1b FLPACKET_COMMON_POP_UP_DIALOG -- LAB_06da5de0 (206) / LAB_06da5fe0 (101).
//
// The decoder is two RpcGetSizedBlock calls (FUN_06da1620) plus a dword.
//
// Retail bug, reproduced: the encoder's second block announces SizeB (06da5ede) but
// reserves and copies SizeA bytes out of BufferB (06da5ee8, 06da5f14 / 06da5f19). The two
// sizes are independent FmtStr flattenings, so the stream desynchronises whenever they
// differ, and the copy over-reads BufferB when SizeA > SizeB.
// ===========================================================================
unsigned int FPacket_FLPACKET_COMMON_POP_UP_DIALOG::Encode(unsigned char** BufferHolder,
                                                           unsigned int Capacity,
                                                           unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));
    // First pair, consistent: length SizeA, SizeA bytes of BufferA.
    if (!RpcPutSizedBlock(Stream, Wire.SizeA, Wire.BufferA)) {            // 06da5e55/06da5e9e
        return Stream.GetError();
    }
    // Second pair, retail's mismatch.
    if (!Stream.PutDword(Wire.SizeB)) {                                   // 06da5ede
        return Stream.GetError();
    }
    // Reserves and copies SizeA bytes out of BufferB.
    if (!Stream.PutBytes(Wire.BufferB, Wire.SizeA)) {                     // 06da5f29
        return Stream.GetError();
    }
    Stream.PutDword(Wire.Buttons);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

unsigned int FPacket_FLPACKET_COMMON_POP_UP_DIALOG::Decode(const unsigned char* Buffer,
                                                           unsigned int Size,
                                                           unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    if (!RpcGetSizedBlock(Stream, Wire.SizeA, Wire.BufferA)) {            // 06da6028
        return Stream.Failed() ? Stream.GetError()
                               : FRpcMarshalStream::kDecodeOverrun;
    }
    if (!RpcGetSizedBlock(Stream, Wire.SizeB, Wire.BufferB)) {            // 06da6033
        return Stream.Failed() ? Stream.GetError()
                               : FRpcMarshalStream::kDecodeOverrun;
    }
    Stream.GetDword(Wire.Buttons);
    if (Stream.Failed()) {
        return Stream.GetError();
    }
    *OutLength = Stream.Length();
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// ===========================================================================
// ch1 0x02 FLPACKET_COMMON_FIREWEAPON -- encoder LAB_06da4f60, decoder LAB_06da5550, the
// FIREWEAPON class's +0x04 / +0x08 slots (vtable PTR_FUN_06db4388, set by ctor FUN_06d9afb0
// with routing header 0x10002). The only codec that changes a field's WIDTH by its value.
//
// Payload (from the ctor): +0x00 ObjectId, +0x04..+0x0c TargetPos (FLT_MAX each), +0x10 the
// hardpoint vector's allocator byte (never read or serialised), _First/_Last/_End at
// +0x14/+0x18/+0x1c -- reproduced by FRetailVector<unsigned short>.
//
// WIRE FORMAT: the routing word, the object id as a dword, then by COMMON.DLL::SinglePlayer
// (both directions consult it):
//   single player -- 12 raw bytes of TargetPos (FUN_06d8f510, a plain three-dword move), one
//       count byte, then one word per hardpoint id. No flag byte.
//   multiplayer -- one flag byte, then each of x, y, z in the width its flag bits chose, then
//       the count byte (unless bit 0x40 says there is exactly one id), then the ids.
//
// TIERS (.rdata): thresholds DAT_06db6130 64.0 and DAT_06db6128 8192.0; small tier
// v * 2^-6 (DAT_06db6124) * 127.0 (DAT_06db3fd8) to a signed byte; medium tier v * 2^-13
// (DAT_06db6120) * 32767.0 (DAT_06db6118) to a signed word; inverses DAT_06db6140 = 64/127 and
// DAT_06db6138 = 8192/32767 (the mantissas are exactly those repeating patterns). The port
// folds retail's two FMULs into one constant; the first factor is an exact power of two, so
// the rounding is identical.
//
// FOUR THINGS TO LEAVE ALONE, all of which read as mistakes and are not:
//  1. Z HAS NO MEDIUM TIER: x and y are tested against both thresholds, z against 64.0 only,
//     so bit 0x20 is never set by any encoder. Both the encoder's writer and the decoder still
//     handle it, so the branch is transcribed and left unreachable, as retail leaves it.
//     Filling in the tier would put bytes on the wire retail's encoder never produces.
//  2. THE TWO ONE-HARDPOINT TESTS DIFFER: bit 0x40 compares the whole int count (06da516d);
//     leaving the count byte off compares only its low byte (06da5466). They disagree at
//     exactly 257 hardpoints.
//  3. THE SINGLE-PLAYER BRANCH HAS NO 0x40 SHORTCUT: it writes the count byte unconditionally.
//  4. THE COUNT IS RECOMPUTED for the flag and again for the write (no caching).
//
// The decoder reads the count as an UNSIGNED byte and loops on a byte counter in both
// branches, so 0 reads nothing and 0xff reads 255 ids.
// ===========================================================================

// |v|, without <cmath>. Retail's FABS + FCOM agree on NaN: an unordered compare falls through
// to the raw-float tier, which is what `!(NaN < limit)` does here too.
static double RpcFireWeaponAbs(double Value) {
    return Value < 0.0 ? -Value : Value;
}

static const double kFireWeaponSmallLimit = 64.0;      // DAT_06db6130
static const double kFireWeaponMediumLimit = 8192.0;   // DAT_06db6128
// DAT_06db6124 * DAT_06db3fd8 and DAT_06db6120 * DAT_06db6118, folded (see above).
static const double kFireWeaponSmallScale = 127.0 / 64.0;
static const double kFireWeaponMediumScale = 32767.0 / 8192.0;
static const double kFireWeaponSmallInvScale = 64.0 / 127.0;      // DAT_06db6140
static const double kFireWeaponMediumInvScale = 8192.0 / 32767.0; // DAT_06db6138

// The per-component width decision (06da50e8). bHasMediumTier is false for z.
static unsigned char RpcFireWeaponPickTier(float Value, unsigned char SmallBit,
                                           unsigned char MediumBit, bool bHasMediumTier) {
    const double Abs = RpcFireWeaponAbs(static_cast<double>(Value));
    if (Abs < kFireWeaponSmallLimit) {
        return SmallBit;
    }
    if (bHasMediumTier && Abs < kFireWeaponMediumLimit) {
        return MediumBit;
    }
    return 0;
}

// 06da51b2 and its y and z copies (retail's three copies differ only in field and bits).
static bool RpcFireWeaponPutComponent(FRpcMarshalStream& Stream, float Value,
                                      unsigned char Flags, unsigned char SmallBit,
                                      unsigned char MediumBit) {
    if ((Flags & SmallBit) != 0) {
        return Stream.PutQuantized(Value, kFireWeaponSmallScale);
    }
    if ((Flags & MediumBit) != 0) {
        return Stream.PutQuantizedWord(Value, kFireWeaponMediumScale);
    }
    // The raw float through x87.
    return Stream.PutFloat(Value);
}

// 06da5702 and its y and z copies.
static bool RpcFireWeaponGetComponent(FRpcMarshalStream& Stream, float& OutValue,
                                      unsigned char Flags, unsigned char SmallBit,
                                      unsigned char MediumBit) {
    if ((Flags & SmallBit) != 0) {
        return Stream.GetQuantizedSigned(OutValue, kFireWeaponSmallInvScale);
    }
    if ((Flags & MediumBit) != 0) {
        return Stream.GetQuantizedWordSigned(OutValue, kFireWeaponMediumInvScale);
    }
    // A dword move, not a conversion.
    return Stream.GetFloat(OutValue);
}

// ===========================================================================
// ch1 0x02 FLPACKET_COMMON_FIREWEAPON -- the adaptive-precision direction codec.
//
// Packet vtable PTR_FUN_06db4388 = { FUN_06d9b000, LAB_06da4f60, LAB_06da5550,
// IServerImpl::GetServerStats }, published by the type's constructor FUN_06d9afb0
// together with routing header 0x10002 (channel 1, opcode 2).
// ===========================================================================
// LAB_06da4f60 -- FIREWEAPON, packet vtable +0x04.
unsigned int FPacket_FLPACKET_COMMON_FIREWEAPON::Encode(unsigned char** BufferHolder,
                                                        unsigned int Capacity,
                                                        unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));
    if (!Stream.PutDword(Wire.ObjectId)) {
        return FRpcMarshalStream::kEncodeOverflow;
    }

    if (SinglePlayer()) {
        // A stack copy of the three floats through the plain three-dword move, in memory
        // order.
        unsigned char VectorBytes[12];
        memcpy(VectorBytes, &Wire.TargetPos, sizeof(VectorBytes));
        if (!Stream.PutBytes(VectorBytes, sizeof(VectorBytes))) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
        // The count byte, unconditionally on this branch.
        const unsigned int SpCount = Wire.Hardpoints.Count();
        if (!Stream.PutByte((unsigned char)(SpCount & 0xffu))) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
        for (unsigned int i = 0; i < SpCount; ++i) {
            if (!Stream.PutWord(Wire.Hardpoints.Begin[i])) {
                return FRpcMarshalStream::kEncodeOverflow;
            }
        }
    } else {
        unsigned char Flags = 0;
        Flags |= RpcFireWeaponPickTier(Wire.TargetPos.x, kFireWeaponXSmall,
                                       kFireWeaponXMedium, true);
        Flags |= RpcFireWeaponPickTier(Wire.TargetPos.y, kFireWeaponYSmall,
                                       kFireWeaponYMedium, true);
        // false: z really is tested against 64.0 only. See note 1 at the top.
        Flags |= RpcFireWeaponPickTier(Wire.TargetPos.z, kFireWeaponZSmall,
                                       kFireWeaponZMedium, false);
        // The full int is compared here, unlike the count-byte test below.
        if (Wire.Hardpoints.Begin != nullptr && Wire.Hardpoints.Count() == 1u) {
            Flags |= kFireWeaponOneHardpoint;
        }
        if (!Stream.PutByte(Flags)) {
            return FRpcMarshalStream::kEncodeOverflow;
        }

        if (!RpcFireWeaponPutComponent(Stream, Wire.TargetPos.x, Flags,
                                       kFireWeaponXSmall, kFireWeaponXMedium)) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
        if (!RpcFireWeaponPutComponent(Stream, Wire.TargetPos.y, Flags,
                                       kFireWeaponYSmall, kFireWeaponYMedium)) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
        if (!RpcFireWeaponPutComponent(Stream, Wire.TargetPos.z, Flags,
                                       kFireWeaponZSmall, kFireWeaponZMedium)) {
            return FRpcMarshalStream::kEncodeOverflow;
        }

        // The count is recomputed, and the byte is SKIPPED when its low byte is 1 -- the
        // decoder recovers that case from bit 0x40 instead.
        const unsigned int MpCount = Wire.Hardpoints.Count();
        const unsigned char CountByte = (unsigned char)(MpCount & 0xffu);
        if (!(Wire.Hardpoints.Begin != nullptr && CountByte == 1u)) {
            if (!Stream.PutByte(CountByte)) {
                return FRpcMarshalStream::kEncodeOverflow;
            }
        }
        for (unsigned int i = 0; i < MpCount; ++i) {
            if (!Stream.PutWord(Wire.Hardpoints.Begin[i])) {
                return FRpcMarshalStream::kEncodeOverflow;
            }
        }
    }

    *OutLength = Stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See FPacketWireStats.
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

// LAB_06da5550 -- FIREWEAPON, packet vtable +0x08.
unsigned int FPacket_FLPACKET_COMMON_FIREWEAPON::Decode(const unsigned char* Buffer,
                                                        unsigned int Size, unsigned int* OutLength) {
    // The decode side is handed the bytes, not a holder; the routing word is already gone,
    // so the cursor starts at the object id.
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);
    if (!Stream.GetDword(Wire.ObjectId)) {
        return FRpcMarshalStream::kDecodeOverrun;
    }

    // Retail rebuilds the hardpoint vector one element at a time at _Last, with
    // COMMON.DLL std::vector<unsigned short>::insert(_Last, 1, v) (IAT .rdata:06db3114) on the
    // single-player branch and the same routine inlined on the multiplayer branch.
    // RpcRetailVectorAppend is that insert, capacity policy and all. It APPENDS: a fresh
    // packet holds the three nulls FUN_06d9afb0 wrote.
    unsigned char Count = 0;
    if (SinglePlayer()) {
        // Twelve bytes straight into TargetPos.
        unsigned char VectorBytes[12];
        if (!Stream.GetBytes(VectorBytes, sizeof(VectorBytes))) {
            return FRpcMarshalStream::kDecodeOverrun;
        }
        memcpy(&Wire.TargetPos, VectorBytes, sizeof(VectorBytes));
        if (!Stream.GetByte(Count)) {
            return FRpcMarshalStream::kDecodeOverrun;
        }
    } else {
        unsigned char Flags = 0;
        if (!Stream.GetByte(Flags)) {
            return FRpcMarshalStream::kDecodeOverrun;
        }
        if (!RpcFireWeaponGetComponent(Stream, Wire.TargetPos.x, Flags,
                                       kFireWeaponXSmall, kFireWeaponXMedium)) {
            return FRpcMarshalStream::kDecodeOverrun;
        }
        if (!RpcFireWeaponGetComponent(Stream, Wire.TargetPos.y, Flags,
                                       kFireWeaponYSmall, kFireWeaponYMedium)) {
            return FRpcMarshalStream::kDecodeOverrun;
        }
        if (!RpcFireWeaponGetComponent(Stream, Wire.TargetPos.z, Flags,
                                       kFireWeaponZSmall, kFireWeaponZMedium)) {
            return FRpcMarshalStream::kDecodeOverrun;
        }
        // Bit 0x40 stands in for a count byte of 1.
        if ((Flags & kFireWeaponOneHardpoint) != 0) {
            Count = 1;
        } else if (!Stream.GetByte(Count)) {
            return FRpcMarshalStream::kDecodeOverrun;
        }
    }

    // An unsigned byte count and a byte counter, so 0 reads nothing.
    for (unsigned int Index = 0; Index < (unsigned int)Count; ++Index) {
        unsigned short Id = 0;
        if (!Stream.GetWord(Id)) {
            return FRpcMarshalStream::kDecodeOverrun;
        }
        RpcRetailVectorAppend(Wire.Hardpoints, Id);
    }

    *OutLength = Stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See FPacketWireStats.
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// ===========================================================================
// ch1 0x12 FLPACKET_COMMON_PLAYER_TRADE -- LAB_06da7030 (+0x04) and LAB_06da7430 (+0x08), the
// slots of vtable PTR_FUN_06db4498 (ctor FUN_06d9bad0, routing header 0x10012, registry size
// 0x44, payload 0x24). One packet type carrying eight logical messages, picked by SubType.
//
// THE SWITCH IS A JUMP TABLE, NOT A BITMASK (encoder 06da70b5, decoder 06da74b0): only the
// eight powers of two map to a case; anything else, including any COMBINATION of bits, goes
// to the default, which writes nothing beyond the sub-type byte. The two index tables differ
// only in which case body the compiler folded 0x80 / 0x20 onto; the bodies are identical.
//
// THE MP FLAG IS READ THE OPPOSITE WAY ROUND IN THE TWO DIRECTIONS (not a transcription slip):
// the encoder's flag is IsMPServer() (06da70ad), the decoder's !IsMPServer() (06da74a8). So
// the trailing ShipId dword is counted in the cursor only when the ENCODING end is the MP
// server and the DECODING end is not -- the same condition between a server and a client.
// The dword is always written by Encode and normally read by Decode (except Decode sub-type
// 0x40, which writes the packet's value into the input); only the cursor bump (bounds check,
// reported length) is conditional, hence the split Reserve / PutDwordUncounted /
// GetDwordUncounted.
//
// RETAIL SLIP, KEPT: the decoder's sub-type 0x40 bounds check stores the ENCODER's error
// code 0x16 (06da7541) where all its other checks store 0x17.
//
// FIELD WIDTHS:
//   payload+0x00 SubType       one BYTE out, read back ZERO-extended.
//   payload+0x04 Reason        one BYTE out, read back SIGN-extended. Sub-type 2 only, and
//                              sub-type 2 sends nothing else -- not even payload+0x08.
//   payload+0x08 ShipId        dword, every sub-type except 2.
//   payload+0x0c Money         dword, sub-type 4 only.
//   payload+0x10 bAccepted     one BYTE out, read back NORMALISED to 0/1. Sub-type 0x40 only.
//   payload+0x14 EquipArchId   dword, sub-types 8 and 0x10.
//   payload+0x18 EquipCount    dword, sub-types 8 and 0x10.
//   payload+0x1c EquipStatus   FLOAT out (x87), a plain dword move back. Sub-type 8 ONLY --
//                              sub-type 0x10's record is four bytes shorter.
//   payload+0x20 EquipId       WORD, sub-types 8 and 0x10.
// No quantizer appears anywhere in either body.
// ===========================================================================

// ===========================================================================
// ch1 0x12 FLPACKET_COMMON_PLAYER_TRADE -- LAB_06da7030 / LAB_06da7430, slots +0x04 and
// +0x08 of PTR_FUN_06db4498 (ctor FUN_06d9bad0, routing header 0x10012). Eight sub-types
// behind one jump table; the inverted IsMPServer test and the decoder's one stray 0x16
// are described above.
// ===========================================================================
// LAB_06da7030 -- PLAYER_TRADE, packet vtable +0x04.
unsigned int FPacket_FLPACKET_COMMON_PLAYER_TRADE::Encode(unsigned char** BufferHolder,
                                                          unsigned int Capacity,
                                                          unsigned int* OutLength) {
    FRpcMarshalStream Stream(*this, *BufferHolder, Capacity);
    Stream.PutHeaderUnchecked(RpcPacketHeaderWord(PacketId));
    // The sub-type goes out as ONE byte.
    if (!Stream.PutByte((unsigned char)(Wire.SubType & 0xffu))) {
        return FRpcMarshalStream::kEncodeOverflow;
    }
    const bool bAccountTrailer = IsMPServer();

    // The trailing dword, shared by every sub-type except 2.
    bool bNeedTrailer = true;

    switch (Wire.SubType) {
    case kPlayerTradeAcceptTrade:
        if (!Stream.PutByte(Wire.bAccepted)) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
        break;
    case kPlayerTradeTerminateTrade:
        // The LOW BYTE of payload+0x04, and nothing more.
        if (!Stream.PutByte((unsigned char)(Wire.Reason & 0xffu))) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
        bNeedTrailer = false;
        break;
    case kPlayerTradeSetTradeMoney:
        if (!Stream.PutDword(Wire.Money)) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
        break;
    case kPlayerTradeAddTradeEquip:
        if (!Stream.PutDword(Wire.EquipArchId) ||
            !Stream.PutDword(Wire.EquipCount) ||
            !Stream.PutFloat(Wire.EquipStatus) ||
            !Stream.PutWord(Wire.EquipId)) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
        break;
    case kPlayerTradeDelTradeEquip:
        // No status float on this branch.
        if (!Stream.PutDword(Wire.EquipArchId) ||
            !Stream.PutDword(Wire.EquipCount) ||
            !Stream.PutWord(Wire.EquipId)) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
        break;
    case kPlayerTradeInitiateTrade:
    case kPlayerTradeStopTradeRequest:
    case kPlayerTradeRequestTrade:
        // These three reserve the trailer unconditionally, with no IsMPServer test.
        Stream.Reserve(4u, FRpcMarshalStream::kEncodeOverflow);
        if (Stream.Failed()) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
        if (!Stream.PutDwordUncounted(Wire.ShipId)) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
        bNeedTrailer = false;
        break;
    default:
        // Anything that is not one of the eight, including any combination of bits.
        bNeedTrailer = false;
        break;
    }

    if (bNeedTrailer) {
        if (bAccountTrailer) {
            Stream.Reserve(4u, FRpcMarshalStream::kEncodeOverflow);
        }
        if (Stream.Failed()) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
        if (!Stream.PutDwordUncounted(Wire.ShipId)) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
    }

    *OutLength = Stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See FPacketWireStats.
    RpcRecordEncodedPacket(PacketId, Stream.Length());
    return 0;
}

// LAB_06da7430 -- PLAYER_TRADE, packet vtable +0x08.
unsigned int FPacket_FLPACKET_COMMON_PLAYER_TRADE::Decode(const unsigned char* Buffer,
                                                          unsigned int Size,
                                                          unsigned int* OutLength) {
    // The buffer is taken WITHOUT a dereference.
    FRpcMarshalStream Stream(*this, const_cast<unsigned char*>(Buffer), Size);

    unsigned char SubTypeByte = 0;
    if (!Stream.GetByte(SubTypeByte)) {
        return FRpcMarshalStream::kDecodeOverrun;
    }
    // Zero-extended, unlike the sub-type 2 field.
    Wire.SubType = (unsigned int)SubTypeByte;
    const bool bAccountTrailer = !IsMPServer();      // INVERTED relative to the encoder

    bool bNeedTrailer = true;

    switch (Wire.SubType) {
    case kPlayerTradeTerminateTrade: {                      // 0x02
        unsigned char Value = 0;
        if (!Stream.GetByte(Value)) {
            return FRpcMarshalStream::kDecodeOverrun;
        }
        // Signed, where the sub-type byte above was not.
        Wire.Reason = (unsigned int)(int)(signed char)Value;
        bNeedTrailer = false;
        break;
    }
    case kPlayerTradeAcceptTrade: {                      // 0x40
        unsigned char Value = 0;
        if (!Stream.GetByte(Value)) {
            return FRpcMarshalStream::kDecodeOverrun;
        }
        // Any non-zero byte comes back as 1.
        Wire.bAccepted = (unsigned char)(Value != 0 ? 1 : 0);
        // The ONE place in this decoder that uses the encoder's error code. Reproduced.
        if (bAccountTrailer) {
            Stream.Reserve(4u, FRpcMarshalStream::kEncodeOverflow);
        }
        if (Stream.Failed()) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
        // Retail writes the EXISTING packet target into the input (06da755b); the pointer
        // advances four bytes even when MP omitted the Reserve.
        if (!Stream.PutDwordUncounted(Wire.ShipId)) {
            return FRpcMarshalStream::kEncodeOverflow;
        }
        bNeedTrailer = false;
        break;
    }
    case kPlayerTradeSetTradeMoney:
        if (!Stream.GetDword(Wire.Money)) {
            return FRpcMarshalStream::kDecodeOverrun;
        }
        break;
    case kPlayerTradeAddTradeEquip: {                  // 0x08
        unsigned int Status = 0;
        if (!Stream.GetDword(Wire.EquipArchId) ||
            !Stream.GetDword(Wire.EquipCount) ||
            // A dword move, so the float's bits come back untouched.
            !Stream.GetDword(Status) ||
            !Stream.GetWord(Wire.EquipId)) {
            return FRpcMarshalStream::kDecodeOverrun;
        }
        memcpy(&Wire.EquipStatus, &Status, sizeof(float));
        break;
    }
    case kPlayerTradeDelTradeEquip:
        if (!Stream.GetDword(Wire.EquipArchId) ||
            !Stream.GetDword(Wire.EquipCount) ||
            !Stream.GetWord(Wire.EquipId)) {
            return FRpcMarshalStream::kDecodeOverrun;
        }
        break;
    case kPlayerTradeInitiateTrade:
    case kPlayerTradeRequestTrade:
    case kPlayerTradeStopTradeRequest:
        Stream.Reserve(4u, FRpcMarshalStream::kDecodeOverrun);
        if (Stream.Failed()) {
            return Stream.GetError();
        }
        if (!Stream.GetDwordUncounted(Wire.ShipId)) {
            return Stream.GetError();
        }
        bNeedTrailer = false;
        break;
    default:
        bNeedTrailer = false;
        break;
    }

    if (bNeedTrailer) {
        if (bAccountTrailer) {
            Stream.Reserve(4u, FRpcMarshalStream::kDecodeOverrun);
        }
        if (Stream.Failed()) {
            return Stream.GetError();
        }
        if (!Stream.GetDwordUncounted(Wire.ShipId)) {
            return Stream.GetError();
        }
    }

    *OutLength = Stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See FPacketWireStats.
    RpcRecordDecodedPacket(PacketId, Stream.Length());
    return 0;
}

// FUN_06d9bad0, the PLAYER_TRADE constructor, zeroes packet+0x20..+0x3c except EquipArchId
// (payload+0x14) = 0xffffffff ("none"); that store lives in
// FPacket_FLPACKET_COMMON_PLAYER_TRADE's constructor in rpc_packet_registry.cpp.
