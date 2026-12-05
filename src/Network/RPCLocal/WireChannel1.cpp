// Encode and Decode slots (vtable +0x04 and +0x08) of the channel-1 packet types that have
// their own codec: UPDATEOBJECT, the hottest packet in the game, TRACTOROBJECTS, CHATMSG,
// POP_UP_DIALOG, FIREWEAPON and PLAYER_TRADE.
//
// Retail: rpclocal.dll, the codec slots of the packet classes.

#include "Containers.h"
#include "Payloads.h"
#include "PacketClasses.h"

#include <new>

// Slot ownership follows the constructor recipe at the head of WireChannel2.cpp:
//   ch1 0x01 FLPACKET_COMMON_UPDATEOBJECT, constructor FUN_06d9af10, routing header 0x10001,
//   vtable 06db4378 = { dtor FUN_06d9af50, Encode LAB_06da49e0, Decode FUN_06da4ca0,
//   dump (IServerImpl::GetServerStats) }.
//
// The constructor seeds 1.0f at packet+0x34 and zeroes +0x38..+0x40: the identity
// quaternion W-first, so payload+0x14 is W and +0x18..+0x20 are X, Y, Z.
//
// The hottest packet in the game (one per moving object per tick): the 0x2c-byte payload
// leaves as 26 bytes of body plus the 2 header bytes, the quaternion and throttle quantised
// to a byte each. Wire order:
//
//     payload+0x00  byte   state
//     payload+0x04  dword  objectID
//     payload+0x08  three dwords (FUN_06d8f510) position
//     payload+0x18  orientation.x  quantised byte
//     payload+0x1c  orientation.y  quantised byte
//     payload+0x20  orientation.z  quantised byte
//     payload+0x14  orientation.w  quantised byte
//     payload+0x28  throttle       quantised byte
//     payload+0x24  timestamp      raw float
//
// The quaternion travels x,y,z,w -- w last -- on both ends (the encoder computes the four
// ftol results in a different order than it writes them; the writes are what count).
//
// Scale 127.0 (DAT_06db3fd8) out, 1/127 (DAT_06db3fe0) back, and all five bytes are read
// back sign-extended: the [-1,+1] tier, not the [0,1] percentage tier.
//
// timestamp is not quantised: FLD/FSTP out, a plain dword back, no FMUL near it.
//
// Both slots end in the shared byte-statistics tail (see PacketWireStats). In single
// player packets are queued by pointer and neither slot is called.

// ===========================================================================
// ch1 0x01 FLPACKET_COMMON_UPDATEOBJECT -- Encode LAB_06da49e0, Decode FUN_06da4ca0
// ===========================================================================

// ===========================================================================
// ch1 codec slots transcribed in WireChannel1.cpp.
// ===========================================================================
unsigned int CCommonUpdateObjectPacket::Encode(unsigned char** bufferHolder,
                                                          unsigned int capacity,
                                                          unsigned int* outLength) {
    // The encoder's buffer argument is a pointer to the buffer pointer.
    RPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));   // FUN_06da1380

    stream.PutByte(m_Wire.state);
    stream.PutDword(m_Wire.objectID);
    stream.PutBytes(&m_Wire.position, 12);                          // FUN_06d8f510

    stream.PutQuantized(m_Wire.orientation.x, RPCMarshalStream::ORIENTATION_SCALE);
    stream.PutQuantized(m_Wire.orientation.y, RPCMarshalStream::ORIENTATION_SCALE);
    stream.PutQuantized(m_Wire.orientation.z, RPCMarshalStream::ORIENTATION_SCALE);
    stream.PutQuantized(m_Wire.orientation.w, RPCMarshalStream::ORIENTATION_SCALE);
    stream.PutQuantized(m_Wire.throttle, RPCMarshalStream::ORIENTATION_SCALE);
    stream.PutFloat(m_Wire.timestamp);

    // FUN_06da13c0 (`XOR EAX,EAX ; RET 0xc`) emits nothing.
    if (stream.Failed()) {
        // Returns 0x16 without writing the out-length.
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CCommonUpdateObjectPacket::Decode(const unsigned char* buffer,
                                                          unsigned int size,
                                                          unsigned int* outLength) {
    // The decoder's buffer argument is the buffer pointer itself (no second dereference).
    RPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // FUN_06da13c0 at the start consumes nothing: the dispatcher already ate the two header
    // bytes, which is why this side's length excludes them.
    if (stream.Failed()) {
        return stream.GetError();
    }

    unsigned char small8 = 0;
    unsigned int scratch = 0;
    if (!stream.GetByte(small8)) { return stream.GetError(); }
    m_Wire.state = small8;
    if (!stream.GetDword(scratch)) { return stream.GetError(); }
    m_Wire.objectID = scratch;
    if (!stream.GetBytes(&m_Wire.position, 12)) { return stream.GetError(); }

    if (!stream.GetQuantizedSigned(m_Wire.orientation.x,
                                   RPCMarshalStream::ORIENTATION_INV_SCALE)) {
        return stream.GetError();
    }
    if (!stream.GetQuantizedSigned(m_Wire.orientation.y,
                                   RPCMarshalStream::ORIENTATION_INV_SCALE)) {
        return stream.GetError();
    }
    if (!stream.GetQuantizedSigned(m_Wire.orientation.z,
                                   RPCMarshalStream::ORIENTATION_INV_SCALE)) {
        return stream.GetError();
    }
    if (!stream.GetQuantizedSigned(m_Wire.orientation.w,
                                   RPCMarshalStream::ORIENTATION_INV_SCALE)) {
        return stream.GetError();
    }
    if (!stream.GetQuantizedSigned(m_Wire.throttle,
                                   RPCMarshalStream::ORIENTATION_INV_SCALE)) {
        return stream.GetError();
    }
    // A plain dword, no scale.
    if (!stream.GetFloat(m_Wire.timestamp)) { return stream.GetError(); }

    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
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
// { dword, word, pad, { allocator, First, Last, End } }, i.e. PayloadCommonTractorObjects.
//
// Wire layout:
//     dword objectID          packet+0x20
//     word  tractorEquipID    packet+0x24
//     word  count
//     count * dword
//
// There is no size field: the count is (Last - First) >> 2 (0 when First is null), but the
// encoder's element loop walks First..Last, not that count.
//
// The decoder's middle is an inlined VC6 std::vector::insert(end, 1, v) with growth to
// size + max(size, 1) (RPCRetailVectorAppend, Containers.h, shared with the FIREWEAPON
// decoder; bare operator new). The retail capacity policy is kept because End feeds the
// next encode. The decoder appends: it never clears the vector the packet already holds.
//
// In single player packets are queued by pointer and neither slot is called.
// ===========================================================================

// 0x06da7a00 / 0x06da7b90 -- ch1 0x1d TRACTOROBJECTS: dword, word, word count, then that
// many dwords appended into the payload's own std::vector<unsigned int>.
// 0x06da7a00 -- Encode.
unsigned int CCommonTractorObjectsPacket::Encode(unsigned char** bufferHolder,
                                                            unsigned int capacity,
                                                            unsigned int* outLength) {
    RPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));   // FUN_06da1380
    if (!stream.PutDword(m_Wire.objectID)) {
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }
    if (!stream.PutWord(m_Wire.tractorEquipID)) {
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }
    const unsigned int count = m_Wire.targetIDs.Count();
    if (!stream.PutWord((unsigned short)(count & 0xffff))) {
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }
    // Walks First..Last, not the count just written.
    for (const unsigned int* it = m_Wire.targetIDs.m_Begin;
         it != m_Wire.targetIDs.m_End; ++it) {
        if (!stream.PutDword(*it)) {
            return RPCMarshalStream::ENCODE_OVERFLOW;
        }
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

// 0x06da7b90 -- Decode.
unsigned int CCommonTractorObjectsPacket::Decode(const unsigned char* buffer,
                                                            unsigned int size,
                                                            unsigned int* outLength) {
    RPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);

    if (!stream.GetDword(m_Wire.objectID)) {
        return stream.GetError();
    }
    if (!stream.GetWord(m_Wire.tractorEquipID)) {
        return stream.GetError();
    }
    unsigned short count = 0;
    if (!stream.GetWord(count)) {
        return stream.GetError();
    }
    // The zero-extended word is compared signed against zero; 0 skips to the tail.
    for (unsigned int index = 0; index < (unsigned int)count; ++index) {
        unsigned int value = 0;
        if (!stream.GetDword(value)) {
            return stream.GetError();
        }
        RPCRetailVectorAppend(m_Wire.targetIDs, value);
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// Slot addresses (vtable, Encode and Decode labels) of the types below:
//   ch1 0x05 CHATMSG                 vtable 06db4428  enc LAB_06da6420  dec LAB_06da65d0
//   ch1 0x1b POP_UP_DIALOG           vtable 06db43d8  enc LAB_06da5de0  dec LAB_06da5fe0

// ===========================================================================
// ch1 0x05 FLPACKET_COMMON_CHATMSG -- LAB_06da6420 (174) / LAB_06da65d0 (154).
//
// { dword size, size bytes, dword targetID, dword senderID } -- the block first, the
// reverse of struct order. Neither side guards the zero-length case (the decoder calls
// operator new(size) unconditionally): PutSizedBlock / GetSizedBlock.
// ===========================================================================
unsigned int CCommonChatMsgPacket::Encode(unsigned char** bufferHolder,
                                                     unsigned int capacity, unsigned int* outLength) {
    RPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    if (!stream.PutSizedBlock(m_Wire.size, m_Wire.buffer)) {              // 06da6495/06da64de
        return stream.GetError();
    }
    stream.PutDword(m_Wire.targetID);
    stream.PutDword(m_Wire.senderID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CCommonChatMsgPacket::Decode(const unsigned char* buffer, unsigned int size,
                                                     unsigned int* outLength) {
    RPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    if (!stream.GetSizedBlock(m_Wire.size, m_Wire.buffer)) {              // 06da6636/06da6686
        return stream.Failed() ? stream.GetError()
                               : RPCMarshalStream::DECODE_OVERRUN;
    }
    stream.GetDword(m_Wire.targetID);
    stream.GetDword(m_Wire.senderID);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch1 0x1b FLPACKET_COMMON_POP_UP_DIALOG -- LAB_06da5de0 (206) / LAB_06da5fe0 (101).
//
// The decoder is two GetSizedBlock calls (FUN_06da1620) plus a dword.
//
// Retail bug, reproduced: the encoder's second block announces sizeB (06da5ede) but
// reserves and copies sizeA bytes out of bufferB (06da5ee8, 06da5f14 / 06da5f19). The two
// sizes are independent FmtStr flattenings, so the stream desynchronises whenever they
// differ, and the copy over-reads bufferB when sizeA > sizeB.
// ===========================================================================
unsigned int CCommonPopUpDialogPacket::Encode(unsigned char** bufferHolder,
                                                           unsigned int capacity,
                                                           unsigned int* outLength) {
    RPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    // First pair, consistent: length sizeA, sizeA bytes of bufferA.
    if (!stream.PutSizedBlock(m_Wire.sizeA, m_Wire.bufferA)) {            // 06da5e55/06da5e9e
        return stream.GetError();
    }
    // Second pair, retail's mismatch.
    if (!stream.PutDword(m_Wire.sizeB)) {                                   // 06da5ede
        return stream.GetError();
    }
    // Reserves and copies sizeA bytes out of bufferB.
    if (!stream.PutBytes(m_Wire.bufferB, m_Wire.sizeA)) {                     // 06da5f29
        return stream.GetError();
    }
    stream.PutDword(m_Wire.buttons);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

unsigned int CCommonPopUpDialogPacket::Decode(const unsigned char* buffer,
                                                           unsigned int size,
                                                           unsigned int* outLength) {
    RPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (stream.Failed()) {
        return stream.GetError();
    }
    if (!stream.GetSizedBlock(m_Wire.sizeA, m_Wire.bufferA)) {            // 06da6028
        return stream.Failed() ? stream.GetError()
                               : RPCMarshalStream::DECODE_OVERRUN;
    }
    if (!stream.GetSizedBlock(m_Wire.sizeB, m_Wire.bufferB)) {            // 06da6033
        return stream.Failed() ? stream.GetError()
                               : RPCMarshalStream::DECODE_OVERRUN;
    }
    stream.GetDword(m_Wire.buttons);
    if (stream.Failed()) {
        return stream.GetError();
    }
    *outLength = stream.Length();
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch1 0x02 FLPACKET_COMMON_FIREWEAPON -- encoder LAB_06da4f60, decoder LAB_06da5550, the
// FIREWEAPON class's +0x04 / +0x08 slots (vtable PTR_FUN_06db4388, set by ctor FUN_06d9afb0
// with routing header 0x10002). The only codec that changes a field's WIDTH by its value.
//
// Payload (from the ctor): +0x00 objectID, +0x04..+0x0c targetPos (FLT_MAX each), +0x10 the
// hardpoint vector's allocator byte (never read or serialised), _First/_Last/_End at
// +0x14/+0x18/+0x1c -- reproduced by RetailVector<unsigned short>.
//
// WIRE FORMAT: the routing word, the object id as a dword, then by COMMON.DLL::SinglePlayer
// (both directions consult it):
//   single player -- 12 raw bytes of targetPos (FUN_06d8f510, a plain three-dword move), one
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

// Helpers local to this file.
namespace
{
    // |v|, without <cmath>. Retail's FABS + FCOM agree on NaN: an unordered compare falls through
    // to the raw-float tier, which is what `!(NaN < limit)` does here too.
    double RPCFireWeaponAbs(double value) {
        return value < 0.0 ? -value : value;
    }

    const double FIRE_WEAPON_SMALL_LIMIT = 64.0;      // DAT_06db6130
    const double FIRE_WEAPON_MEDIUM_LIMIT = 8192.0;   // DAT_06db6128
    // DAT_06db6124 * DAT_06db3fd8 and DAT_06db6120 * DAT_06db6118, folded (see above).
    const double FIRE_WEAPON_SMALL_SCALE = 127.0 / 64.0;
    const double FIRE_WEAPON_MEDIUM_SCALE = 32767.0 / 8192.0;
    const double FIRE_WEAPON_SMALL_INV_SCALE = 64.0 / 127.0;      // DAT_06db6140
    const double FIRE_WEAPON_MEDIUM_INV_SCALE = 8192.0 / 32767.0; // DAT_06db6138

    // The per-component width decision (06da50e8). hasMediumTier is false for z.
    unsigned char RPCFireWeaponPickTier(float value, unsigned char smallBit,
                                        unsigned char mediumBit, bool hasMediumTier) {
        const double abs = RPCFireWeaponAbs((double)value);
        if (abs < FIRE_WEAPON_SMALL_LIMIT) {
            return smallBit;
        }
        if (hasMediumTier && abs < FIRE_WEAPON_MEDIUM_LIMIT) {
            return mediumBit;
        }
        return 0;
    }

    // 06da51b2 and its y and z copies (retail's three copies differ only in field and bits).
    bool RPCFireWeaponPutComponent(RPCMarshalStream& stream, float value,
                                   unsigned char flags, unsigned char smallBit,
                                   unsigned char mediumBit) {
        if ((flags & smallBit) != 0) {
            return stream.PutQuantized(value, FIRE_WEAPON_SMALL_SCALE);
        }
        if ((flags & mediumBit) != 0) {
            return stream.PutQuantizedWord(value, FIRE_WEAPON_MEDIUM_SCALE);
        }
        // The raw float through x87.
        return stream.PutFloat(value);
    }

    // 06da5702 and its y and z copies.
    bool RPCFireWeaponGetComponent(RPCMarshalStream& stream, float& outValue,
                                   unsigned char flags, unsigned char smallBit,
                                   unsigned char mediumBit) {
        if ((flags & smallBit) != 0) {
            return stream.GetQuantizedSigned(outValue, FIRE_WEAPON_SMALL_INV_SCALE);
        }
        if ((flags & mediumBit) != 0) {
            return stream.GetQuantizedWordSigned(outValue, FIRE_WEAPON_MEDIUM_INV_SCALE);
        }
        // A dword move, not a conversion.
        return stream.GetFloat(outValue);
    }
} // namespace

// ===========================================================================
// ch1 0x02 FLPACKET_COMMON_FIREWEAPON -- the adaptive-precision direction codec.
//
// Packet vtable PTR_FUN_06db4388 = { FUN_06d9b000, LAB_06da4f60, LAB_06da5550,
// IServerImpl::GetServerStats }, published by the type's constructor FUN_06d9afb0
// together with routing header 0x10002 (channel 1, opcode 2).
// ===========================================================================
// LAB_06da4f60 -- FIREWEAPON, packet vtable +0x04.
unsigned int CCommonFireWeaponPacket::Encode(unsigned char** bufferHolder,
                                                        unsigned int capacity,
                                                        unsigned int* outLength) {
    RPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    if (!stream.PutDword(m_Wire.objectID)) {
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }

    if (SinglePlayer()) {
        // A stack copy of the three floats through the plain three-dword move, in memory
        // order.
        unsigned char vectorBytes[12];
        memcpy(vectorBytes, &m_Wire.targetPos, sizeof(vectorBytes));
        if (!stream.PutBytes(vectorBytes, sizeof(vectorBytes))) {
            return RPCMarshalStream::ENCODE_OVERFLOW;
        }
        // The count byte, unconditionally on this branch.
        const unsigned int spCount = m_Wire.hardpoints.Count();
        if (!stream.PutByte((unsigned char)(spCount & 0xff))) {
            return RPCMarshalStream::ENCODE_OVERFLOW;
        }
        for (unsigned int i = 0; i < spCount; ++i) {
            if (!stream.PutWord(m_Wire.hardpoints.m_Begin[i])) {
                return RPCMarshalStream::ENCODE_OVERFLOW;
            }
        }
    } else {
        unsigned char flags = 0;
        flags |= RPCFireWeaponPickTier(m_Wire.targetPos.x, FIRE_WEAPON_X_SMALL,
                                       FIRE_WEAPON_X_MEDIUM, true);
        flags |= RPCFireWeaponPickTier(m_Wire.targetPos.y, FIRE_WEAPON_Y_SMALL,
                                       FIRE_WEAPON_Y_MEDIUM, true);
        // false: z really is tested against 64.0 only. See note 1 at the top.
        flags |= RPCFireWeaponPickTier(m_Wire.targetPos.z, FIRE_WEAPON_Z_SMALL,
                                       FIRE_WEAPON_Z_MEDIUM, false);
        // The full int is compared here, unlike the count-byte test below.
        if (m_Wire.hardpoints.m_Begin != nullptr && m_Wire.hardpoints.Count() == 1) {
            flags |= FIRE_WEAPON_ONE_HARDPOINT;
        }
        if (!stream.PutByte(flags)) {
            return RPCMarshalStream::ENCODE_OVERFLOW;
        }

        if (!RPCFireWeaponPutComponent(stream, m_Wire.targetPos.x, flags,
                                       FIRE_WEAPON_X_SMALL, FIRE_WEAPON_X_MEDIUM)) {
            return RPCMarshalStream::ENCODE_OVERFLOW;
        }
        if (!RPCFireWeaponPutComponent(stream, m_Wire.targetPos.y, flags,
                                       FIRE_WEAPON_Y_SMALL, FIRE_WEAPON_Y_MEDIUM)) {
            return RPCMarshalStream::ENCODE_OVERFLOW;
        }
        if (!RPCFireWeaponPutComponent(stream, m_Wire.targetPos.z, flags,
                                       FIRE_WEAPON_Z_SMALL, FIRE_WEAPON_Z_MEDIUM)) {
            return RPCMarshalStream::ENCODE_OVERFLOW;
        }

        // The count is recomputed, and the byte is SKIPPED when its low byte is 1 -- the
        // decoder recovers that case from bit 0x40 instead.
        const unsigned int mpCount = m_Wire.hardpoints.Count();
        const unsigned char countByte = (unsigned char)(mpCount & 0xff);
        if (!(m_Wire.hardpoints.m_Begin != nullptr && countByte == 1)) {
            if (!stream.PutByte(countByte)) {
                return RPCMarshalStream::ENCODE_OVERFLOW;
            }
        }
        for (unsigned int i = 0; i < mpCount; ++i) {
            if (!stream.PutWord(m_Wire.hardpoints.m_Begin[i])) {
                return RPCMarshalStream::ENCODE_OVERFLOW;
            }
        }
    }

    *outLength = stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See PacketWireStats.
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

// LAB_06da5550 -- FIREWEAPON, packet vtable +0x08.
unsigned int CCommonFireWeaponPacket::Decode(const unsigned char* buffer,
                                                        unsigned int size, unsigned int* outLength) {
    // The decode side is handed the bytes, not a holder; the routing word is already gone,
    // so the cursor starts at the object id.
    RPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.GetDword(m_Wire.objectID)) {
        return RPCMarshalStream::DECODE_OVERRUN;
    }

    // Retail rebuilds the hardpoint vector one element at a time at _Last, with
    // COMMON.DLL std::vector<unsigned short>::insert(_Last, 1, v) (IAT .rdata:06db3114) on the
    // single-player branch and the same routine inlined on the multiplayer branch.
    // RPCRetailVectorAppend is that insert, capacity policy and all. It APPENDS: a fresh
    // packet holds the three nulls FUN_06d9afb0 wrote.
    unsigned char count = 0;
    if (SinglePlayer()) {
        // Twelve bytes straight into targetPos.
        unsigned char vectorBytes[12];
        if (!stream.GetBytes(vectorBytes, sizeof(vectorBytes))) {
            return RPCMarshalStream::DECODE_OVERRUN;
        }
        memcpy(&m_Wire.targetPos, vectorBytes, sizeof(vectorBytes));
        if (!stream.GetByte(count)) {
            return RPCMarshalStream::DECODE_OVERRUN;
        }
    } else {
        unsigned char flags = 0;
        if (!stream.GetByte(flags)) {
            return RPCMarshalStream::DECODE_OVERRUN;
        }
        if (!RPCFireWeaponGetComponent(stream, m_Wire.targetPos.x, flags,
                                       FIRE_WEAPON_X_SMALL, FIRE_WEAPON_X_MEDIUM)) {
            return RPCMarshalStream::DECODE_OVERRUN;
        }
        if (!RPCFireWeaponGetComponent(stream, m_Wire.targetPos.y, flags,
                                       FIRE_WEAPON_Y_SMALL, FIRE_WEAPON_Y_MEDIUM)) {
            return RPCMarshalStream::DECODE_OVERRUN;
        }
        if (!RPCFireWeaponGetComponent(stream, m_Wire.targetPos.z, flags,
                                       FIRE_WEAPON_Z_SMALL, FIRE_WEAPON_Z_MEDIUM)) {
            return RPCMarshalStream::DECODE_OVERRUN;
        }
        // Bit 0x40 stands in for a count byte of 1.
        if ((flags & FIRE_WEAPON_ONE_HARDPOINT) != 0) {
            count = 1;
        } else if (!stream.GetByte(count)) {
            return RPCMarshalStream::DECODE_OVERRUN;
        }
    }

    // An unsigned byte count and a byte counter, so 0 reads nothing.
    for (unsigned int index = 0; index < (unsigned int)count; ++index) {
        unsigned short id = 0;
        if (!stream.GetWord(id)) {
            return RPCMarshalStream::DECODE_OVERRUN;
        }
        RPCRetailVectorAppend(m_Wire.hardpoints, id);
    }

    *outLength = stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See PacketWireStats.
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// ===========================================================================
// ch1 0x12 FLPACKET_COMMON_PLAYER_TRADE -- LAB_06da7030 (+0x04) and LAB_06da7430 (+0x08), the
// slots of vtable PTR_FUN_06db4498 (ctor FUN_06d9bad0, routing header 0x10012, registry size
// 0x44, payload 0x24). One packet type carrying eight logical messages, picked by subType.
//
// THE SWITCH IS A JUMP TABLE, NOT A BITMASK (encoder 06da70b5, decoder 06da74b0): only the
// eight powers of two map to a case; anything else, including any COMBINATION of bits, goes
// to the default, which writes nothing beyond the sub-type byte. The two index tables differ
// only in which case body the compiler folded 0x80 / 0x20 onto; the bodies are identical.
//
// THE MP FLAG IS READ THE OPPOSITE WAY ROUND IN THE TWO DIRECTIONS (not a transcription slip):
// the encoder's flag is IsMPServer() (06da70ad), the decoder's !IsMPServer() (06da74a8). So
// the trailing shipID dword is counted in the cursor only when the ENCODING end is the MP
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
//   payload+0x00 subType       one BYTE out, read back ZERO-extended.
//   payload+0x04 reason        one BYTE out, read back SIGN-extended. Sub-type 2 only, and
//                              sub-type 2 sends nothing else -- not even payload+0x08.
//   payload+0x08 shipID        dword, every sub-type except 2.
//   payload+0x0c money         dword, sub-type 4 only.
//   payload+0x10 accepted     one BYTE out, read back NORMALISED to 0/1. Sub-type 0x40 only.
//   payload+0x14 equipArchID   dword, sub-types 8 and 0x10.
//   payload+0x18 equipCount    dword, sub-types 8 and 0x10.
//   payload+0x1c equipStatus   FLOAT out (x87), a plain dword move back. Sub-type 8 ONLY --
//                              sub-type 0x10's record is four bytes shorter.
//   payload+0x20 equipID       WORD, sub-types 8 and 0x10.
// No quantizer appears anywhere in either body.
// ===========================================================================

// ===========================================================================
// ch1 0x12 FLPACKET_COMMON_PLAYER_TRADE -- LAB_06da7030 / LAB_06da7430, slots +0x04 and
// +0x08 of PTR_FUN_06db4498 (ctor FUN_06d9bad0, routing header 0x10012). Eight sub-types
// behind one jump table; the inverted IsMPServer test and the decoder's one stray 0x16
// are described above.
// ===========================================================================
// LAB_06da7030 -- PLAYER_TRADE, packet vtable +0x04.
unsigned int CCommonPlayerTradePacket::Encode(unsigned char** bufferHolder,
                                                          unsigned int capacity,
                                                          unsigned int* outLength) {
    RPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    // The sub-type goes out as ONE byte.
    if (!stream.PutByte((unsigned char)(m_Wire.subType & 0xff))) {
        return RPCMarshalStream::ENCODE_OVERFLOW;
    }
    const bool accountTrailer = IsMPServer();

    // The trailing dword, shared by every sub-type except 2.
    bool needTrailer = true;

    switch (m_Wire.subType) {
    case PLAYER_TRADE_ACCEPT_TRADE:
        if (!stream.PutByte(m_Wire.accepted)) {
            return RPCMarshalStream::ENCODE_OVERFLOW;
        }
        break;
    case PLAYER_TRADE_TERMINATE_TRADE:
        // The LOW BYTE of payload+0x04, and nothing more.
        if (!stream.PutByte((unsigned char)(m_Wire.reason & 0xff))) {
            return RPCMarshalStream::ENCODE_OVERFLOW;
        }
        needTrailer = false;
        break;
    case PLAYER_TRADE_SET_TRADE_MONEY:
        if (!stream.PutDword(m_Wire.money)) {
            return RPCMarshalStream::ENCODE_OVERFLOW;
        }
        break;
    case PLAYER_TRADE_ADD_TRADE_EQUIP:
        if (!stream.PutDword(m_Wire.equipArchID) ||
            !stream.PutDword(m_Wire.equipCount) ||
            !stream.PutFloat(m_Wire.equipStatus) ||
            !stream.PutWord(m_Wire.equipID)) {
            return RPCMarshalStream::ENCODE_OVERFLOW;
        }
        break;
    case PLAYER_TRADE_DEL_TRADE_EQUIP:
        // No status float on this branch.
        if (!stream.PutDword(m_Wire.equipArchID) ||
            !stream.PutDword(m_Wire.equipCount) ||
            !stream.PutWord(m_Wire.equipID)) {
            return RPCMarshalStream::ENCODE_OVERFLOW;
        }
        break;
    case PLAYER_TRADE_INITIATE_TRADE:
    case PLAYER_TRADE_STOP_TRADE_REQUEST:
    case PLAYER_TRADE_REQUEST_TRADE:
        // These three reserve the trailer unconditionally, with no IsMPServer test.
        stream.Reserve(4, RPCMarshalStream::ENCODE_OVERFLOW);
        if (stream.Failed()) {
            return RPCMarshalStream::ENCODE_OVERFLOW;
        }
        if (!stream.PutDwordUncounted(m_Wire.shipID)) {
            return RPCMarshalStream::ENCODE_OVERFLOW;
        }
        needTrailer = false;
        break;
    default:
        // Anything that is not one of the eight, including any combination of bits.
        needTrailer = false;
        break;
    }

    if (needTrailer) {
        if (accountTrailer) {
            stream.Reserve(4, RPCMarshalStream::ENCODE_OVERFLOW);
        }
        if (stream.Failed()) {
            return RPCMarshalStream::ENCODE_OVERFLOW;
        }
        if (!stream.PutDwordUncounted(m_Wire.shipID)) {
            return RPCMarshalStream::ENCODE_OVERFLOW;
        }
    }

    *outLength = stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See PacketWireStats.
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

// LAB_06da7430 -- PLAYER_TRADE, packet vtable +0x08.
unsigned int CCommonPlayerTradePacket::Decode(const unsigned char* buffer,
                                                          unsigned int size,
                                                          unsigned int* outLength) {
    // The buffer is taken WITHOUT a dereference.
    RPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);

    unsigned char subTypeByte = 0;
    if (!stream.GetByte(subTypeByte)) {
        return RPCMarshalStream::DECODE_OVERRUN;
    }
    // Zero-extended, unlike the sub-type 2 field.
    m_Wire.subType = (unsigned int)subTypeByte;
    const bool accountTrailer = !IsMPServer();      // INVERTED relative to the encoder

    bool needTrailer = true;

    switch (m_Wire.subType) {
    case PLAYER_TRADE_TERMINATE_TRADE: {                      // 0x02
        unsigned char value = 0;
        if (!stream.GetByte(value)) {
            return RPCMarshalStream::DECODE_OVERRUN;
        }
        // Signed, where the sub-type byte above was not.
        m_Wire.reason = (unsigned int)(int)(signed char)value;
        needTrailer = false;
        break;
    }
    case PLAYER_TRADE_ACCEPT_TRADE: {                      // 0x40
        unsigned char value = 0;
        if (!stream.GetByte(value)) {
            return RPCMarshalStream::DECODE_OVERRUN;
        }
        // Any non-zero byte comes back as 1.
        m_Wire.accepted = (unsigned char)(value != 0 ? 1 : 0);
        // The ONE place in this decoder that uses the encoder's error code. Reproduced.
        if (accountTrailer) {
            stream.Reserve(4, RPCMarshalStream::ENCODE_OVERFLOW);
        }
        if (stream.Failed()) {
            return RPCMarshalStream::ENCODE_OVERFLOW;
        }
        // Retail writes the EXISTING packet target into the input (06da755b); the pointer
        // advances four bytes even when MP omitted the Reserve.
        if (!stream.PutDwordUncounted(m_Wire.shipID)) {
            return RPCMarshalStream::ENCODE_OVERFLOW;
        }
        needTrailer = false;
        break;
    }
    case PLAYER_TRADE_SET_TRADE_MONEY:
        if (!stream.GetDword(m_Wire.money)) {
            return RPCMarshalStream::DECODE_OVERRUN;
        }
        break;
    case PLAYER_TRADE_ADD_TRADE_EQUIP: {                  // 0x08
        unsigned int status = 0;
        if (!stream.GetDword(m_Wire.equipArchID) ||
            !stream.GetDword(m_Wire.equipCount) ||
            // A dword move, so the float's bits come back untouched.
            !stream.GetDword(status) ||
            !stream.GetWord(m_Wire.equipID)) {
            return RPCMarshalStream::DECODE_OVERRUN;
        }
        memcpy(&m_Wire.equipStatus, &status, sizeof(float));
        break;
    }
    case PLAYER_TRADE_DEL_TRADE_EQUIP:
        if (!stream.GetDword(m_Wire.equipArchID) ||
            !stream.GetDword(m_Wire.equipCount) ||
            !stream.GetWord(m_Wire.equipID)) {
            return RPCMarshalStream::DECODE_OVERRUN;
        }
        break;
    case PLAYER_TRADE_INITIATE_TRADE:
    case PLAYER_TRADE_REQUEST_TRADE:
    case PLAYER_TRADE_STOP_TRADE_REQUEST:
        stream.Reserve(4, RPCMarshalStream::DECODE_OVERRUN);
        if (stream.Failed()) {
            return stream.GetError();
        }
        if (!stream.GetDwordUncounted(m_Wire.shipID)) {
            return stream.GetError();
        }
        needTrailer = false;
        break;
    default:
        needTrailer = false;
        break;
    }

    if (needTrailer) {
        if (accountTrailer) {
            stream.Reserve(4, RPCMarshalStream::DECODE_OVERRUN);
        }
        if (stream.Failed()) {
            return stream.GetError();
        }
        if (!stream.GetDwordUncounted(m_Wire.shipID)) {
            return stream.GetError();
        }
    }

    *outLength = stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See PacketWireStats.
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// FUN_06d9bad0, the PLAYER_TRADE constructor, zeroes packet+0x20..+0x3c except equipArchID
// (payload+0x14) = 0xffffffff ("none"); that store lives in
// CCommonPlayerTradePacket's constructor in PacketRegistry.cpp.
