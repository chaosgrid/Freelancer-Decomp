// Encode and Decode slots (vtable +0x04 and +0x08) of the channel-2 CHARACTERINFO packet, with
// the string and id-block helpers they use.
//
// Retail: rpclocal.dll, the codec slots of the packet class FLPACKET_SERVER_CHARACTERINFO.

#include "Containers.h"
#include "Payloads.h"

// Retail imports COMMON.DLL EquipDesc::is_internal (.rdata:06db30d8) and ::make_internal
// (.rdata:06db3070) and uses them as the hardpoint gate on both sides of the wire.
// The CREATESHIP / CREATESOLAR codec's other COMMON imports (IAT slots from the call bytes):
// [06db3108] Archetype::LargeIDToSmallID, [06db3000] SmallIDToLargeID, [06db3110]
// GetArchMaxHitPts, [06db305c] SinglePlayer, and the data import [06db3100] SUBOBJ_ID_NONE
// (the slot holds the ADDRESS of the ushort).
#include "Common/CmnMisc.h"
#include "PacketClasses.h"

#include <cstddef>
#include <cstring>
#include <map>
#include <new>
#include <string>
#include "ContainersInternal.h"

// ===========================================================================
// ch2 0x03 CHARACTERINFO -- the wire codec, packet vtable slots +0x04 / +0x08.
//
// Retail LAB_06d949d0 (encode) and FUN_06d934d0 (decode). Both walk the payload with the
// RPCMarshalStream idiom (Cursor += Width; if (Cursor > Limit) Error = code; if (Error) bail;
// access; Ptr += Width). Error is sticky; 0x16 out, 0x17 back.
//
// FIELD ORDER, which is NOT the struct's order; the decoder mirrors it exactly:
//
//   header    u16   FUN_06da1380, cursor starts at 2
//   count     u8    (byte)m_Wire.records.m_Size, read from packet+0x2c
//   per record, walking packet+0x28's dummy-node ring:
//     nameLen u16 + nameLen bytes of the CHARACTER_ID at rec+0x000
//     u8    rec+0x200
//     u8    rec+0x201
//     u16   characterName length in CHARACTERS + 2*length bytes
//     u16   description length in CHARACTERS + 2*length bytes
//     u32   rec+0x224, +0x22c, +0x228  (note the 22c/228 SWAP)
//     u32   rec+0x230, +0x234, +0x238, +0x23c, +0x240, +0x244
//     u32   rec+0x248, +0x24c, +0x250, +0x254, +0x258, +0x25c
//     comCostume: u8 present; then A+0x04, A+0x00, A+0x08, A+0x0c,
//             A+0x10 = m_Count, then m_Count*4 bytes from A+0x14
//     baseCostume: the same, from rec+0x278
//     u8    rec+0x260 = the equipment element count
//     per equipment record e (the whole list at *(rec+0x264)):
//       u32 e+0x04, float e+0x08, u32 e+0x00, u16 e+0x0c,
//       u8 e+0x0e, u8 e+0x0f, u16 e+0x10 = byte count,
//       then that many bytes from e+0x14
//     u32   rec+0x270 = the collision list's m_Size
//     per collision node N (the ring at rec+0x26c):
//       u16 (low half of N.id), float N.healthBits
//   tail      u32   packet+0x20
//   trailer         FUN_06da13c0, a no-op
//
// The header has no limit test (PutHeaderUnchecked). The name is memcpy'd into the 0x200-byte
// CHARACTER_ID with the full wire length and terminated at rec[nameLen], unbounded, as retail.
// ===========================================================================

// Helpers local to this file.
namespace
{
    // 06d94a92: strlen, bounded here by the buffer retail scans, which is always NUL-terminated.
    unsigned int RPCCharacterIDLength(const CharacterID& id) {
        unsigned int length = 0;
        while (length < (unsigned int)sizeof(id.m_Buffer) && id.m_Buffer[length] != '\0') {
            ++length;
        }
        return length;
    }

    // The id block's five scalars and its array, in the encoder's order.
    void RPCEncodeIDBlock(RPCMarshalStream& stream, const RPCCostumeWire* block) {
        if (block == nullptr) {
            stream.PutByte(0);
            return;
        }
        stream.PutByte(1);
        stream.PutDword(block->m_Body);
        stream.PutDword(block->m_Head);
        stream.PutDword(block->m_LeftHand);
        stream.PutDword(block->m_RightHand);
        stream.PutDword((unsigned int)block->m_Count);
        // m_Count DWORDS as m_Count*4 bytes from +0x14; no zero test.
        stream.PutBytes(block->m_IDs, (unsigned int)block->m_Count * 4);
    }

    bool RPCDecodeIDBlock(RPCMarshalStream& stream, RPCCostumeWire** out) {
        *out = nullptr;
        unsigned char present = 0;
        if (!stream.GetByte(present)) {
            return false;
        }
        if (present == 0) {
            return true;
        }
        // 06d93be5 new(0x18): the null test only skips the zero stores; a null block is stored and
        // written through, exactly as retail does.
        RPCCostumeWire* block = static_cast<RPCCostumeWire*>(
            ::operator new(sizeof(RPCCostumeWire), std::nothrow));
        if (block != nullptr) {
            block->m_IDs = nullptr;
            block->m_Count = 0;
            block->m_RightHand = 0;
            block->m_LeftHand = 0;
            block->m_Body = 0;
            block->m_Head = 0;
        }
        *out = block;
        unsigned int scratch = 0;
        if (!stream.GetDword(scratch)) { return false; }
        block->m_Body = scratch;
        if (!stream.GetDword(scratch)) { return false; }
        block->m_Head = scratch;
        if (!stream.GetDword(scratch)) { return false; }
        block->m_LeftHand = scratch;
        if (!stream.GetDword(scratch)) { return false; }
        block->m_RightHand = scratch;
        if (!stream.GetDword(scratch)) { return false; }
        block->m_Count = (int)scratch;
        if ((unsigned int)block->m_Count != 0) {            // unsigned
            const unsigned int bytes = (unsigned int)block->m_Count << 2;
            // Untested allocation, stored at once; the stream bound is checked only AFTER it.
            block->m_IDs = static_cast<unsigned int*>(::operator new(bytes, std::nothrow));
            if (!stream.GetBytes(block->m_IDs, bytes)) {
                return false;
            }
        }
        return true;
    }
} // namespace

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
// Both report the byte count through arg3 and return 0, or RPCMarshalStream's 0x16 / 0x17.
//
// Encode's count INCLUDES the two header bytes FUN_06da1380 writes; decode's does NOT,
// because its header hook FUN_06da13c0 is a no-op -- the dispatcher has already consumed
// the header.
// ===========================================================================
unsigned int CDAPCharacterInfo::Encode(unsigned char** bufferHolder,
                                                           unsigned int capacity,
                                                           unsigned int* outLength) {
    RPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));   // FUN_06da1380

    // The LOW BYTE of the list's m_Size.
    const unsigned char count = (unsigned char)(m_Wire.records.m_Size & 0xff);
    stream.PutByte(count);
    // An empty count OR an empty ring skips straight to the tail.
    if (count != 0 && m_Wire.records.m_Head != nullptr) {
        for (const RPCCharacterInfoWireNode* node = m_Wire.records.m_Head->next;
             node != m_Wire.records.m_Head && !stream.Failed(); node = node->next) {
            const RPCCharacterInfoWireRecord* record = node->value;
            if (record == nullptr) {
                continue;
            }
            const unsigned int nameLen = RPCCharacterIDLength(record->characterID);
            stream.PutWord((unsigned short)nameLen);
            stream.PutBytes(record->characterID.m_Buffer, nameLen);
            stream.PutByte(record->isRestart);
            stream.PutByte(record->isAutoSave);
            // The length is in CHARACTERS and the run is 2*that.
            const unsigned short lenA = (unsigned short)(record->characterName.size() & 0xffff);
            stream.PutWord(lenA);
            stream.PutBytes(lenA != 0 ? record->characterName.data() : nullptr,
                            (unsigned int)lenA * 2);
            const unsigned short lenB = (unsigned short)(record->description.size() & 0xffff);
            stream.PutWord(lenB);
            stream.PutBytes(lenB != 0 ? record->description.data() : nullptr,
                            (unsigned int)lenB * 2);
            stream.PutDword(record->descripStrID);
            stream.PutDword(record->timestampHigh);
            stream.PutDword(record->timestampLow);
            stream.PutDword(record->shipArchetype);
            stream.PutDword(record->money);
            stream.PutDword(record->systemID);
            stream.PutDword(record->baseID);
            stream.PutDword(record->locationID);
            stream.PutDword(record->voiceID);
            stream.PutDword(record->rank);
            stream.PutDword(record->Field_0x24c);
            stream.PutDword(record->hullStatusBits);                   // x87 in retail
            stream.PutDword(record->numKills);
            stream.PutDword(record->numMissionFailures);
            stream.PutDword(record->numMissionSuccesses);
            RPCEncodeIDBlock(stream, record->comCostume);
            RPCEncodeIDBlock(stream, record->baseCostume);
            // The stored count byte, then the WHOLE list. Retail trusts the two to agree
            // (FUN_06d955c0 derives the byte from the list's size); reproduced rather than
            // recomputed.
            stream.PutByte(record->equipmentCount);
            // The header is tested; the dummy and each node's record are not.
            const RPCEquipWireListHeader* equip = record->equipment.GetList();
            if (equip != nullptr) {
                for (const RPCEquipWireNode* item = equip->head->next;
                     item != equip->head && !stream.Failed(); item = item->next) {
                    const RPCEquipWireRecord* e = item->value;
                    stream.PutDword((unsigned int)e->count);        // e+0x04
                    stream.PutFloat(e->health);                     // e+0x08
                    stream.PutDword(e->archID);                     // e+0x00
                    stream.PutWord(e->id);                          // e+0x0c
                    stream.PutByte(e->equipped);                   // e+0x0e
                    stream.PutByte(e->mission);                  // e+0x0f
                    stream.PutWord(e->hardpointSize);               // e+0x10
                    // A BYTE count, unlike the two strings above.
                    stream.PutBytes(e->hardpoint, e->hardpointSize);
                }
            }
            stream.PutDword(record->collisionGroups.m_Size);          // rec+0x270
            // The dummy of the record ctor's list (+0x26c), used untested.
            for (const RPCCollisionGroupNode* group = record->collisionGroups.m_Head->next;
                 group != record->collisionGroups.m_Head && !stream.Failed();
                 group = group->next) {
                // Only the LOW HALF of the first dword travels, which fits CollisionGroupDesc
                // as { ushort Id; ushort Pad; float Health; } (Archetype.h).
                stream.PutWord((unsigned short)(group->value.id & 0xffff));
                stream.PutDword(group->value.healthBits);                 // x87 in retail
            }
        }
    }
    stream.PutDword(m_Wire.saveFailureCount);                               // packet+0x20
    // The trailer FUN_06da13c0 emits nothing.
    *outLength = stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See PacketWireStats.
    if (!stream.Failed()) {
        RPCRecordEncodedPacket(m_PacketID, stream.Length());
    }
    return stream.GetError();
}

unsigned int CDAPCharacterInfo::Decode(const unsigned char* buffer,
                                                           unsigned int size,
                                                           unsigned int* outLength) {
    // The buffer pointer is taken DIRECTLY, and the decoder reads no header.
    RPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);

    unsigned char count = 0;
    if (!stream.GetByte(count)) {
        return stream.GetError();
    }
    for (unsigned int index = 0; index < (unsigned int)count; ++index) {
        // new(0x27c): a failed allocation skips the record's whole body -- no bytes are read
        // for it -- and the loop goes on with the next index.
        RPCCharacterInfoWireRecord* record = new (std::nothrow) RPCCharacterInfoWireRecord();
        if (record == nullptr) {
            continue;
        }
        // The record constructor's std::list at +0x268 (the dummy node).
        record->collisionGroups.Init();

        // Every failed read below returns the error at once: the record is not in the packet
        // list yet, and retail neither frees it nor reports a length. The port leaks it the
        // same way.
        unsigned short length = 0;
        unsigned int scratch = 0;

        // The length word, then memcpy of the FULL wire length into the 0x200-byte
        // CHARACTER_ID and `rec[len] = 0` -- no bound, like retail.
        if (!stream.GetWord(length)) {
            return stream.GetError();
        }
        char* nameBytes = record->characterID.m_Buffer;
        if (!stream.GetBytes(nameBytes, (unsigned int)length)) {
            return stream.GetError();
        }
        nameBytes[length] = '\0';
        if (!stream.GetByte(record->isRestart)) { return stream.GetError(); }
        if (!stream.GetByte(record->isAutoSave)) { return stream.GetError(); }
        // The CHARACTER count, append(count, ' ') (FUN_06d94420), then 2*count bytes over it.
        if (!stream.GetWord(length)) {
            return stream.GetError();
        }
        record->characterName.append((size_t)length, L' ');
        if (!stream.GetBytes(length != 0 ? &record->characterName[0] : nullptr,
                             (unsigned int)length * 2)) {
            return stream.GetError();
        }
        if (!stream.GetWord(length)) {
            return stream.GetError();
        }
        record->description.append((size_t)length, L' ');
        if (!stream.GetBytes(length != 0 ? &record->description[0] : nullptr,
                             (unsigned int)length * 2)) {
            return stream.GetError();
        }
        if (!stream.GetDword(record->descripStrID)) { return stream.GetError(); }
        if (!stream.GetDword(record->timestampHigh)) { return stream.GetError(); }
        if (!stream.GetDword(record->timestampLow)) { return stream.GetError(); }
        if (!stream.GetDword(record->shipArchetype)) { return stream.GetError(); }
        if (!stream.GetDword(record->money)) { return stream.GetError(); }
        if (!stream.GetDword(record->systemID)) { return stream.GetError(); }
        if (!stream.GetDword(record->baseID)) { return stream.GetError(); }
        if (!stream.GetDword(record->locationID)) { return stream.GetError(); }
        if (!stream.GetDword(record->voiceID)) { return stream.GetError(); }
        if (!stream.GetDword(record->rank)) { return stream.GetError(); }
        if (!stream.GetDword(record->Field_0x24c)) { return stream.GetError(); }
        if (!stream.GetDword(record->hullStatusBits)) { return stream.GetError(); }
        if (!stream.GetDword(record->numKills)) { return stream.GetError(); }
        if (!stream.GetDword(record->numMissionFailures)) { return stream.GetError(); }
        if (!stream.GetDword(record->numMissionSuccesses)) { return stream.GetError(); }
        if (!RPCDecodeIDBlock(stream, &record->comCostume)) {
            return stream.GetError();
        }
        if (!RPCDecodeIDBlock(stream, &record->baseCostume)) {
            return stream.GetError();
        }
        if (!stream.GetByte(record->equipmentCount)) {
            return stream.GetError();
        }
        for (unsigned int i = 0; i < (unsigned int)record->equipmentCount; ++i) {
            // A failed allocation skips this element's reads and goes to the next index.
            RPCEquipWireRecord* e = static_cast<RPCEquipWireRecord*>(
                ::operator new(sizeof(RPCEquipWireRecord), std::nothrow));
            if (e == nullptr) {
                continue;
            }
            RPCContainerInitRecord(e);
            if (!stream.GetDword(scratch)) { return stream.GetError(); }   // e+0x04
            e->count = (int)scratch;
            if (!stream.GetFloat(e->health)) { return stream.GetError(); } // e+0x08
            if (!stream.GetDword(e->archID)) { return stream.GetError(); } // e+0x00
            if (!stream.GetWord(e->id)) { return stream.GetError(); }      // e+0x0c
            if (!stream.GetByte(e->equipped)) { return stream.GetError(); }
            if (!stream.GetByte(e->mission)) { return stream.GetError(); }
            if (!stream.GetWord(e->hardpointSize)) { return stream.GetError(); }
            // new(hardpointSize) UNCONDITIONALLY (a zero length gives a zero-byte block),
            // untested, and stored before the stream bound check.
            e->hardpoint = static_cast<char*>(
                ::operator new((unsigned int)e->hardpointSize, std::nothrow));
            if (!stream.GetBytes(e->hardpoint, e->hardpointSize)) {
                return stream.GetError();
            }
            record->equipment.PushBack(e);
        }
        if (!stream.GetDword(scratch)) {                             // rec+0x270
            return stream.GetError();
        }
        for (unsigned int i = 0; i < scratch; ++i) {
            // The node is spliced in FIRST, its value initialised from the stack pair {count
            // just read, residue}; the residue is overwritten by the dword read (0 here). The
            // word read overwrites only the low half of the first dword, so its high half
            // keeps the count's high half.
            RPCCollisionGroupNode* group =
                RPCCollisionGroupListPushBack(&record->collisionGroups, scratch, 0);
            unsigned short groupID = 0;
            if (!stream.GetWord(groupID)) {
                return stream.GetError();
            }
            group->value.id = (group->value.id & 0xffff0000) | (unsigned int)groupID;
            if (!stream.GetDword(group->value.healthBits)) {
                return stream.GetError();
            }
        }
        m_Wire.records.PushBack(record);
    }
    stream.GetDword(m_Wire.saveFailureCount);                               // packet+0x20
    *outLength = stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See PacketWireStats.
    if (!stream.Failed()) {
        RPCRecordDecodedPacket(m_PacketID, stream.Length());
    }
    return stream.GetError();
}
