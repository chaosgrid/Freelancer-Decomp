// The hardpoint-name dictionary and the shared create-object codec: the 0x7c-byte header and
// the Encode and Decode slots of the channel-2 CREATESHIP and CREATESOLAR packets.
//
// Retail: rpclocal.dll, the codec slots of the packet classes.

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
// The hardpoint-name dictionary -- FUN_06da2820 (build), FUN_06da2980 (name -> code),
// FUN_06da2a80 (code -> name).
//
// Only the CREATESHIP/CREATESOLAR equipment codec uses it, as a name compressor: a known
// hardpoint ships as one byte instead of a length byte plus the string.
//
// The dictionary is a fixed, null-terminated array of char* in rpclocal's .data
// (06dbb770..06dbb814, terminator 06dbb818); it is not read from a file and cannot grow.
// FUN_06da2820 runs once from the packet factory's construction (06d95f07), filling the
// std::map at .data:06dbbf64 and the count at .data:06dbbf78. Codes start at 1:
// FUN_06da2a80 indexes DAT_06dbb76c[code], so code 0 means "not in the dictionary".
//
// The gap is retail's, not a transcription slip: there is no HpRunningLight08 or 09.
// ===========================================================================
static const char* const g_RPCHardpointNames[] = {
    nullptr,               // code 0 -- DAT_06dbb76c itself, never a valid hardpoint
    "HpCM01",              // 06dbb770
    "HpCargo01",
    "HpCargo02",
    "HpContrail01",
    "HpContrail02",
    "HpDockLight01",
    "HpDockLight02",
    "HpDockLight03",
    "HpHeadlight",
    "HpMine01",
    "HpRunningLight01",
    "HpRunningLight02",
    "HpRunningLight03",
    "HpRunningLight04",
    "HpRunningLight05",
    "HpRunningLight06",
    "HpRunningLight07",
    "HpRunningLight10",    // no 08 / 09 in retail
    "HpRunningLight11",
    "HpRunningLight12",
    "HpRunningLight13",
    "HpShield01",
    "HpThruster01",
    "HpTurret01",
    "HpTurret02",
    "HpTurret03",
    "HpTurret04",
    "HpTurret05",
    "HpTurret06",
    "HpTurret07",
    "HpTurret08",
    "HpTurret09",
    "HpTurret_U1_01",
    "HpTurret_U1_02",
    "HpTurret_U1_03",
    "HpTurret_U1_04",
    "HpTurret_U1_05",
    "HpTurret_U3_01",
    "HpWeapon01",
    "HpWeapon02",
    "HpWeapon03",
    "HpWeapon04",          // 06dbb814
    nullptr                // 06dbb818, the terminator
};

// .data:06dbbf64, a CRT-initialised global as in retail. Its builder runs from the
// packet factory's constructor (FUN_06d95e50 / RPCGetPacketFactory, reached only from
// IServerImpl::Startup, IClient slot 10 or DumpPacketStats), long after static initialisation.
static std::map<std::string, int> g_RPCHardpointMap;

// .data:06dbbf78, the count FUN_06da2820 leaves: 42.
static unsigned int g_RPCHardpointCount = 0;

// FUN_06da2820. Codes start at 1.
void RPCBuildHardpointDictionary() {
    g_RPCHardpointCount = 0;
    int code = 1;
    for (const char* const* entry = &g_RPCHardpointNames[1]; *entry != nullptr; ++entry) {
        g_RPCHardpointMap[std::string(*entry)] = code;
        ++code;
        ++g_RPCHardpointCount;
    }
}

// FUN_06da2980: the map's find on a std::string of the argument; 0 on a miss.
unsigned int RPCHardpointNameToCode(const char* name) {
    std::map<std::string, int>::const_iterator it = g_RPCHardpointMap.find(std::string(name));
    if (it == g_RPCHardpointMap.end()) {
        return 0;
    }
    return static_cast<unsigned int>(it->second);
}

// FUN_06da2a80. The upper bound is an UNSIGNED compare against the BUILT count, so the valid
// range is [1, count].
const char* RPCHardpointCodeToName(unsigned int code) {
    if (code == 0) {
        return nullptr;
    }
    if (code > g_RPCHardpointCount) {
        return nullptr;
    }
    return g_RPCHardpointNames[code];
}

// ===========================================================================
// ch2 0x04 CREATESHIP / 0x42 CREATESOLAR -- the shared 0x7c-byte header codec
//
// Encoder FUN_06da3720, decoder FUN_06da4020. Neither is a whole packet codec: both are
// called from the concrete type's Encode/Decode slot (06d97d20 / 06d98250 for CREATESHIP,
// 06dac7c0 / 06daca80 for CREATESOLAR) after the routing header, and each type's own tail
// follows on return. Every byte below belongs to RPCCreateObjectWire (Wire+0xNN ==
// packet+0x20+0xNN) and stops at Wire+0x6c: the DamageList's four tail members
// (packet+0x8c..0x98) are NOT touched; only the node chain and the Size at packet+0x88 travel.
//
// Both take three stack arguments that they never read; they run entirely off the packet's
// four marshalling dwords, so the port passes only the CRPCMarshalStream view.
//
// RETURN: 0, or the direction's sticky error (0x16 encode, 0x17 decode).
// ===========================================================================

// 06da3ba0 -- one equipment record.
static void RPCEncodeCreateObjectEquip(CRPCMarshalStream& stream,
                                       const RPCEquipWireRecord* record) {
    unsigned char flags = 0;
    if (record->equipped != 0) {
        flags |= EQUIP_RECORD_EQUIPPED;
    }
    if (record->mission != 0) {
        flags |= EQUIP_RECORD_MISSION;
    }
    // A SIGNED compare on the int count.
    if (record->count > 255) {
        flags |= EQUIP_RECORD_WIDE_COUNT;
    }
    // UNSIGNED, on the ushort id.
    if (record->id > 255) {
        flags |= EQUIP_RECORD_WIDE_ID;
    }
    // No hardpoint at all, a dictionary hit, or a literal string.
    unsigned char hardpointCode = 0;
    if (record->hardpoint == nullptr) {
        flags |= EQUIP_RECORD_NO_HARDPOINT;
    } else {
        hardpointCode =
            static_cast<unsigned char>(RPCHardpointNameToCode(record->hardpoint) & 0xffu);
        if (hardpointCode == 0) {
            flags |= EQUIP_RECORD_HARDPOINT_TEXT;
        }
    }
    if (record->count == 1) {
        flags |= EQUIP_RECORD_UNIT_COUNT;
    }
    // float vs double 1.0 (.rdata:06db3c58): the bit is set only on equality, so an
    // undamaged item ships no status byte.
    if (static_cast<double>(record->status) == 1.0) {
        flags |= EQUIP_RECORD_FULL_HEALTH;
    }

    stream.PutByte(flags);
    if ((flags & EQUIP_RECORD_UNIT_COUNT) == 0) {
        if ((flags & EQUIP_RECORD_WIDE_COUNT) != 0) {
            stream.PutDword(static_cast<unsigned int>(record->count));
        } else {
            stream.PutByte(static_cast<unsigned char>(
                static_cast<unsigned int>(record->count) & 0xffu));
        }
    }
    if ((flags & EQUIP_RECORD_FULL_HEALTH) == 0) {
        // status * 255.0 (DAT_06db60f0), ftol, one byte.
        stream.PutQuantized(record->status, CRPCMarshalStream::PERCENT_SCALE);
    }
    stream.PutWord(Archetype::LargeIDToSmallID(record->archID));
    if ((flags & EQUIP_RECORD_WIDE_ID) != 0) {
        stream.PutWord(record->id);
    } else {
        stream.PutByte(static_cast<unsigned char>(record->id & 0xffu));
    }
    if ((flags & EQUIP_RECORD_NO_HARDPOINT) != 0) {
        return;
    }
    if ((flags & EQUIP_RECORD_HARDPOINT_TEXT) != 0) {
        // Retail sends the LOW BYTE of hardpointSize as the length but the whole WORD's worth
        // of bytes, so a name of 256 bytes or more would ship a truncated length with a
        // full-length body. Retail's own names top out at fifteen characters; reproduced.
        stream.PutByte(static_cast<unsigned char>(record->hardpointSize & 0xffu));
        stream.PutBytes(record->hardpoint, record->hardpointSize);
    } else {
        stream.PutByte(hardpointCode);
    }
}

// 06da4421 -- the same record, read back.
static bool RPCDecodeCreateObjectEquip(CRPCMarshalStream& stream,
                                       RPCEquipWireRecord* record) {
    unsigned char flags = 0;
    if (!stream.GetByte(flags)) {
        return false;
    }
    // Both bits land as a plain 0/1, not as the mask.
    record->mission = static_cast<unsigned char>((flags >> 1) & 0x01u);
    record->equipped = static_cast<unsigned char>(flags & 0x01u);

    unsigned int scratch = 0;
    if ((flags & EQUIP_RECORD_UNIT_COUNT) != 0) {
        record->count = 1;
    } else if ((flags & EQUIP_RECORD_WIDE_COUNT) != 0) {
        if (!stream.GetDword(scratch)) {
            return false;
        }
        record->count = static_cast<int>(scratch);
    } else {
        unsigned char narrow = 0;
        if (!stream.GetByte(narrow)) {
            return false;
        }
        record->count = static_cast<int>(narrow);                        // zero-extended
    }

    if ((flags & EQUIP_RECORD_FULL_HEALTH) != 0) {
        // Exactly 1.0f, the constant the encoder compared against.
        record->status = 1.0f;
    } else if (!stream.GetQuantizedUnsigned(record->status,
                                            CRPCMarshalStream::PERCENT_INV_SCALE)) {
        return false;
    }

    unsigned short smallValue = 0;
    if (!stream.GetWord(smallValue)) {
        return false;
    }
    record->archID = Archetype::SmallIDToLargeID(smallValue);

    if ((flags & EQUIP_RECORD_WIDE_ID) != 0) {
        if (!stream.GetWord(record->id)) {
            return false;
        }
    } else {
        unsigned char narrow = 0;
        if (!stream.GetByte(narrow)) {
            return false;
        }
        record->id = static_cast<unsigned short>(narrow);                // zero-extended
    }

    if ((flags & EQUIP_RECORD_NO_HARDPOINT) != 0) {
        // Both fields cleared again, though the record had already been zeroed.
        record->hardpointSize = 0;
        record->hardpoint = nullptr;
        return true;
    }
    unsigned char raw = 0;
    if ((flags & EQUIP_RECORD_HARDPOINT_TEXT) != 0) {
        if (!stream.GetByte(raw)) {
            return false;
        }
        record->hardpointSize = static_cast<unsigned short>(raw);
        if (record->hardpointSize == 0) {
            return true;
        }
        // Untested allocation, stored at once, bound checked after.
        record->hardpoint = static_cast<char*>(
            ::operator new(record->hardpointSize, std::nothrow));
        return stream.GetBytes(record->hardpoint, record->hardpointSize);
    }
    if (!stream.GetByte(raw)) {
        return false;
    }
    // An out-of-range code simply leaves the record hardpointless, which is how retail
    // survives a dictionary mismatch between the two ends of the wire.
    const char* name = RPCHardpointCodeToName(static_cast<unsigned int>(raw));
    if (name == nullptr) {
        return true;
    }
    // strlen+1, stored WITH the terminator; the copy includes the terminator too.
    unsigned int length = 0;
    while (name[length] != '\0') {
        ++length;
    }
    ++length;
    record->hardpointSize = static_cast<unsigned short>(length & 0xffffu);
    // Untested allocation of the stored WORD.
    record->hardpoint = static_cast<char*>(
        ::operator new(static_cast<unsigned int>(record->hardpointSize), std::nothrow));
    unsigned int index = 0;
    do {
        record->hardpoint[index] = name[index];
    } while (name[index++] != '\0');
    return true;
}

// The decoder's collision-group node splice (06da4764) is RPCCollisionGroupListPushBack above.

unsigned int RPCEncodeCreateObjectHeader(CRPCMarshalStream& stream,
                                         const RPCCreateObjectWire* wire) {
    stream.PutDword(wire->m_ObjID);
    // The archetype id goes out narrowed to 16 bits and comes back through SmallIDToLargeID.
    stream.PutWord(Archetype::LargeIDToSmallID(wire->m_ArchetypeNickname));
    stream.PutDword(wire->m_DockingBaseID);
    stream.PutDword(static_cast<unsigned int>(wire->m_VibeGroupID));
    // The swap is retail's: packet+0x34 (Wire+0x14) goes out BEFORE packet+0x30.
    stream.PutDword(wire->m_CostumeBody);
    stream.PutDword(wire->m_CostumeHead);
    // The count goes as a BYTE off the int field.
    stream.PutByte(static_cast<unsigned char>(
        static_cast<unsigned int>(wire->m_IDCount) & 0xffu));
    // m_IDCount DWORDS, checked and copied as m_IDCount*4 bytes.
    stream.PutBytes(wire->m_IDs, static_cast<unsigned int>(wire->m_IDCount) * 4u);
    stream.PutDword(wire->m_VoiceID);
    // One 12-byte check, then a plain three-dword copy (FUN_06d8f510), not a quantizer.
    stream.PutBytes(&wire->m_PosX, 12u);
    // Four ftol(f * 127.0) bytes. Memory order is w,x,y,z but the wire order is x,y,z,w --
    // m_OrientW goes LAST.
    stream.PutQuantized(wire->m_OrientX, CRPCMarshalStream::ORIENTATION_SCALE);
    stream.PutQuantized(wire->m_OrientY, CRPCMarshalStream::ORIENTATION_SCALE);
    stream.PutQuantized(wire->m_OrientZ, CRPCMarshalStream::ORIENTATION_SCALE);
    stream.PutQuantized(wire->m_OrientW, CRPCMarshalStream::ORIENTATION_SCALE);
    {
        // 06da3a9c, the hull fraction: m_HitPts read as a SIGNED int and rounded to float
        // before the divide by GetArchMaxHitPts(m_ArchetypeNickname), then * 255.0, ftol, one
        // byte.
        const float hullPoints = static_cast<float>(static_cast<int>(wire->m_HitPts));
        const int maxHitPts = Archetype::GetArchMaxHitPts(wire->m_ArchetypeNickname);
        unsigned char percent = 0;
        if (maxHitPts != 0) {
            const double scaled = (static_cast<double>(hullPoints) /
                                   static_cast<double>(maxHitPts)) *
                                  CRPCMarshalStream::PERCENT_SCALE;
            percent = static_cast<unsigned char>(
                static_cast<unsigned long>(static_cast<long>(scaled)) & 0xffu);
        }
        // maxHitPts == 0 cannot be reached through Common.dll (GetArchMaxHitPts defaults
        // to 1 on a miss). If it ever were, retail's FDIVR would produce an infinity and
        // its ftol would return 0x80000000, whose low byte is 0 -- which is the byte the
        // branch above emits. So this is retail's result without retail's undefined cast.
        stream.PutByte(percent);
    }
    if (SinglePlayer()) {
        stream.PutDword(wire->m_LoadoutID);
    }
    // The handle's list pointer is null until the first push_back. A null list ships a zero
    // COUNT and no records, which is not the same code path as a present-but-empty list.
    const RPCEquipWireListHeader* equip = wire->m_Equipment.GetList();
    if (equip == nullptr) {
        stream.PutWord(static_cast<unsigned short>(0));
    } else {
        // The LOW WORD of the list's size.
        stream.PutWord(static_cast<unsigned short>(equip->size & 0xffffu));
        // The dummy is used untested, and so is each node's record (unlike CHARACTERINFO's
        // encoder, which tests it). RPCCreateObjectHeaderWrite builds every list, so every
        // dummy exists here.
        for (const RPCEquipWireNode* node = equip->head->next;
             node != equip->head && !stream.Failed(); node = node->next) {
            RPCEncodeCreateObjectEquip(stream, node->value);
        }
    }
    // The LOW BYTE of the list's size (packet+0x7c): the collision-group count is ONE BYTE
    // here, unlike CHARACTERINFO's dword.
    stream.PutByte(static_cast<unsigned char>(wire->collisionGroups.size() & 0xffu));
    for (std::list<CollisionGroupDesc>::const_iterator group = wire->collisionGroups.begin();
         group != wire->collisionGroups.end() && !stream.Failed(); ++group) {
        // One byte of the Id, where CHARACTERINFO sends a word.
        stream.PutByte(static_cast<unsigned char>(group->Id & 0xffu));
        // Health, a FLOAT in [0,1], quantized * 255 (CHARACTERINFO sends it raw).
        stream.PutQuantized(group->Health, CRPCMarshalStream::PERCENT_SCALE);
    }
    if (!SinglePlayer()) {
        return stream.GetError();
    }
    // The DamageList's size (packet+0x88) as a whole dword.
    stream.PutDword(static_cast<unsigned int>(wire->damage.Entries.size()));
    for (std::list<DamageEntry>::const_iterator entry = wire->damage.Entries.begin();
         entry != wire->damage.Entries.end() && !stream.Failed(); ++entry) {
        // SubObjId (value+0x00), Fate (value+0x08), HitPts (value+0x04) -- the middle field
        // goes out LAST.
        stream.PutWord(entry->SubObjId);
        stream.PutDword(static_cast<unsigned int>(entry->Fate));
        stream.PutFloat(entry->HitPts);
    }
    return stream.GetError();
}

unsigned int RPCDecodeCreateObjectHeader(CRPCMarshalStream& stream,
                                         RPCCreateObjectWire* wire) {
    if (!stream.GetDword(wire->m_ObjID)) {
        return stream.GetError();
    }
    unsigned short smallValue = 0;
    if (!stream.GetWord(smallValue)) {
        return stream.GetError();
    }
    wire->m_ArchetypeNickname = Archetype::SmallIDToLargeID(smallValue);
    if (!stream.GetDword(wire->m_DockingBaseID)) {
        return stream.GetError();
    }
    unsigned int scratch = 0;
    if (!stream.GetDword(scratch)) {
        return stream.GetError();
    }
    wire->m_VibeGroupID = static_cast<int>(scratch);
    if (!stream.GetDword(wire->m_CostumeBody)) {
        return stream.GetError();
    }
    if (!stream.GetDword(wire->m_CostumeHead)) {
        return stream.GetError();
    }
    // The two fields the encoder never sends are cleared here, the only thing in either
    // direction that touches packet+0x38 / +0x3c.
    wire->m_CostumeLeftHand = 0;
    wire->m_CostumeRightHand = 0;

    unsigned char narrow = 0;
    if (!stream.GetByte(narrow)) {
        return stream.GetError();
    }
    wire->m_IDCount = static_cast<int>(narrow);                            // zero-extended
    if (wire->m_IDCount != 0) {
        // Untested allocation, stored at once.
        wire->m_IDs = static_cast<unsigned int*>(
            ::operator new(static_cast<unsigned int>(wire->m_IDCount) * 4u, std::nothrow));
        if (!stream.GetBytes(wire->m_IDs, static_cast<unsigned int>(wire->m_IDCount) * 4u)) {
            return stream.GetError();
        }
    }
    if (!stream.GetDword(wire->m_VoiceID)) {
        return stream.GetError();
    }
    // One 12-byte check, then the plain three-dword copy (FUN_06d8f510), mirrored.
    if (!stream.GetBytes(&wire->m_PosX, 12u)) {
        return stream.GetError();
    }
    {
        // Retail reads all FOUR bytes first and only then converts, so a short stream leaves
        // none of the four fields written.
        unsigned char raw[4] = { 0, 0, 0, 0 };
        for (unsigned int index = 0; index < 4u; ++index) {
            if (!stream.GetByte(raw[index])) {
                return stream.GetError();
            }
        }
        // Sign-extended, then * (1/127).
        wire->m_OrientX = static_cast<float>(
            static_cast<double>(static_cast<signed char>(raw[0])) *
            CRPCMarshalStream::ORIENTATION_INV_SCALE);
        wire->m_OrientY = static_cast<float>(
            static_cast<double>(static_cast<signed char>(raw[1])) *
            CRPCMarshalStream::ORIENTATION_INV_SCALE);
        wire->m_OrientZ = static_cast<float>(
            static_cast<double>(static_cast<signed char>(raw[2])) *
            CRPCMarshalStream::ORIENTATION_INV_SCALE);
        wire->m_OrientW = static_cast<float>(
            static_cast<double>(static_cast<signed char>(raw[3])) *
            CRPCMarshalStream::ORIENTATION_INV_SCALE);
    }
    {
        // 06da435d, the hull fraction back to absolute hit points: GetArchMaxHitPts *
        // (ZERO-extended byte * 1/255), ftol. The decoder multiplies by the reciprocal where
        // the encoder divided, and widens WITHOUT sign where the orientation bytes widened
        // WITH it.
        unsigned char percent = 0;
        if (!stream.GetByte(percent)) {
            return stream.GetError();
        }
        const double maxHitPts =
            static_cast<double>(Archetype::GetArchMaxHitPts(wire->m_ArchetypeNickname));
        const double fraction = static_cast<double>(static_cast<unsigned int>(percent)) *
                                CRPCMarshalStream::PERCENT_INV_SCALE;
        wire->m_HitPts = static_cast<unsigned int>(
            static_cast<long>(maxHitPts * fraction));
    }
    if (SinglePlayer()) {
        if (!stream.GetDword(wire->m_LoadoutID)) {
            return stream.GetError();
        }
    }

    unsigned short count = 0;
    if (!stream.GetWord(count)) {
        return stream.GetError();
    }
    for (unsigned int index = 0; index < static_cast<unsigned int>(count); ++index) {
        RPCEquipWireRecord* record = static_cast<RPCEquipWireRecord*>(
            ::operator new(sizeof(RPCEquipWireRecord), std::nothrow));
        if (record == nullptr) {
            // Retail SKIPS the record and keeps looping, leaving the stream pointing at a
            // record body it never reads.
            continue;
        }
        RPCContainerInitRecord(record);
        if (!RPCDecodeCreateObjectEquip(stream, record)) {
            // A stream error: retail returns with the record not yet in the list -- leaked,
            // and so it is here.
            return stream.GetError();
        }
        wire->m_Equipment.PushBack(record);
    }

    unsigned char groupCount = 0;
    if (!stream.GetByte(groupCount)) {
        return stream.GetError();
    }
    for (unsigned int index = 0; index < static_cast<unsigned int>(groupCount); ++index) {
        // The node is spliced in FIRST, its value copied from an unwritten stack pair
        // (residue in retail, 0 here); the reads then fill it in place.
        CollisionGroupDesc blank = {};
        wire->collisionGroups.push_back(blank);
        CollisionGroupDesc& group = wire->collisionGroups.back();
        unsigned char groupID = 0;
        if (!stream.GetByte(groupID)) {
            return stream.GetError();
        }
        // Only the Id WORD is written (a zero-extended byte).
        group.Id = static_cast<unsigned short>(groupID);
        float health = 0.0f;
        if (!stream.GetQuantizedUnsigned(health,
                                         CRPCMarshalStream::PERCENT_INV_SCALE)) {
            return stream.GetError();
        }
        group.Health = health;
    }

    if (!SinglePlayer()) {
        return stream.GetError();
    }
    unsigned int damageCount = 0;
    if (!stream.GetDword(damageCount)) {
        return stream.GetError();
    }
    // A zero count is simply the end of the packet.
    if (damageCount == 0) {
        return stream.GetError();
    }
    for (unsigned int index = 0; index < damageCount; ++index) {
        // Retail appends a default DamageEntry { SUBOBJ_ID_NONE, -1.0f, 0 } (untested 0x14
        // node) and bumps the list's size (packet+0x88, the port's Count) first; the reads
        // then fill the node in place, so a short stream leaves the defaults in it.
        wire->damage.Entries.push_back(DamageEntry());
        ++wire->damage.Count;
        DamageEntry& entry = wire->damage.Entries.back();
        if (!stream.GetWord(entry.SubObjId)) {
            return stream.GetError();
        }
        unsigned int fate = 0;
        if (!stream.GetDword(fate)) {
            return stream.GetError();
        }
        entry.Fate = static_cast<DamageEntry::SubObjFate>(fate);
        // Four raw bytes into value+0x04, the float HitPts.
        if (!stream.GetFloat(entry.HitPts)) {
            return stream.GetError();
        }
    }
    return stream.GetError();
}

// ===========================================================================
// The four OUTER wire slots -- ch2 0x04 CREATESHIP and ch2 0x42 CREATESOLAR
//
//   0x06d97d20 CREATESHIP  encode   0x06d98250 CREATESHIP  decode
//   0x06dac7c0 CREATESOLAR encode   0x06daca80 CREATESOLAR decode
//
// Each is the packet vtable's own +0x04 / +0x08 entry. Shape, identical in all four:
//   1. fill packet+0x10..0x1c -- Cursor = 0, Limit = arg2, Ptr = the buffer, Error = 0;
//   2. the routing-header hook -- FUN_06da1380 out (two bytes, cursor := 2),
//      FUN_06da13c0 back (a no-op, the dispatcher already ate them);
//   3. the shared 0x7c header, FUN_06da3720 / FUN_06da4020;
//   4. this type's own tail, below;
//   5. FUN_06da13c0 again as the trailer hook, in BOTH directions;
//   6. *arg3 = the cursor, then the per-type statistics record.
//
// The DamageList's four tail members (packet+0x8c..0x98: bDestroyed, cause, inflictor id and
// inflictor owner) do NOT travel: no slot touches payload below +0x7c, and the shared codec
// stops at packet+0x88. They exist only on the in-process FUN_06d8c830 / FUN_06d84ed0 path.
//
// Argument asymmetry: encode's arg1 is a pointer TO the buffer pointer (06d97d37 / 06dac7d4
// dereference it); decode's arg1 IS the buffer (06d9826b / 06daca9a).
//
// The epilogue's statistics record (FUN_06da16b0 -> FUN_06da1730 on .data:DAT_06dbbf4c) is
// RPCRecordEncodedPacket / RPCRecordDecodedPacket (rpc_transport.cpp). The decode side's
// maximum really is `if (Cursor > Max + 2) Max = Cursor + 2` (06d985ea), NOT
// `if (Cursor + 2 > Max)`; both decoders emit it identically, so it is retail's.
// ===========================================================================

// Both create-object slots move packet+0xa0..0xa8 as ONE twelve-byte run, so the three
// members must be adjacent with no padding.
//
// The port's shared header is not retail's 0x7c bytes (its two containers are this
// toolchain's std::list and DamageList), so each tail is pinned RELATIVE to its first field:
// retail offset minus 0x7c on the right-hand side.
static_assert(offsetof(PayloadServerCreateShip, usingTradelane) == sizeof(RPCCreateObjectWire),
              "CREATESHIP's tail follows the shared header directly");
static_assert(offsetof(PayloadServerCreateSolar, destructible) == sizeof(RPCCreateObjectWire),
              "CREATESOLAR's tail follows the shared header directly");
static_assert(offsetof(PayloadServerCreateShip, velXBits) -
                  offsetof(PayloadServerCreateShip, usingTradelane) == 0x80 - 0x7c,
              "the twelve-byte run starts at CREATESHIP payload+0x80");
static_assert(offsetof(PayloadServerCreateShip, velY) -
                  offsetof(PayloadServerCreateShip, usingTradelane) == 0x84 - 0x7c,
              "FUN_06d8f510 moves packet+0xa0, +0xa4 and +0xa8 back to back");
static_assert(offsetof(PayloadServerCreateShip, velZ) -
                  offsetof(PayloadServerCreateShip, usingTradelane) == 0x88 - 0x7c,
              "FUN_06d8f510 moves packet+0xa0, +0xa4 and +0xa8 back to back");
static_assert(offsetof(PayloadServerCreateShip, throttle) -
                  offsetof(PayloadServerCreateShip, usingTradelane) == 0x98 - 0x7c,
              "the 127.0-quantized float is CREATESHIP payload+0x98");
static_assert(offsetof(PayloadServerCreateShip, displayNameLength) -
                  offsetof(PayloadServerCreateShip, usingTradelane) == 0xb8 - 0x7c,
              "the wide display name is length at payload+0xb8, buffer at +0xbc");
static_assert(sizeof(PayloadServerCreateShip) -
                  offsetof(PayloadServerCreateShip, usingTradelane) == 0xcc - 0x7c,
              "CREATESHIP's tail is 0x50 bytes (retail payload 0xcc)");
static_assert(offsetof(PayloadServerCreateSolar, nameASize) -
                  offsetof(PayloadServerCreateSolar, destructible) == 0x80 - 0x7c,
              "FUN_06da1620 is handed &payload+0x80 for CREATESOLAR's first name block");
static_assert(offsetof(PayloadServerCreateSolar, nameBSize) -
                  offsetof(PayloadServerCreateSolar, destructible) == 0x88 - 0x7c,
              "FUN_06da1620 is handed &payload+0x88 for CREATESOLAR's second name block");
static_assert(sizeof(PayloadServerCreateSolar) -
                  offsetof(PayloadServerCreateSolar, destructible) == 0x98 - 0x7c,
              "CREATESOLAR's tail is 0x1c bytes (retail payload 0x98)");

// The create-object encoders inline this pair twice each (CREATESHIP 06d9803b / 06d980d8,
// CREATESOLAR 06dac923 / 06dac9aa).
bool RPCPutSizedBlock(CRPCMarshalStream& stream, unsigned int size,
                      const void* buffer) {
    if (!stream.PutDword(size)) {
        return false;
    }
    return stream.PutBytes(buffer, size);
}

// FUN_06da1620, the decode-side counterpart, called with a pointer to the CONTIGUOUS
// {Size, Buffer} pair. Retail allocates BEFORE the second bounds check, so the pointer is
// stored even when the read then fails -- the packet's destructor frees it either way.
bool RPCGetSizedBlock(CRPCMarshalStream& stream, unsigned int& outSize,
                      void*& outBuffer) {
    if (!stream.GetDword(outSize)) {
        return false;
    }
    outBuffer = ::operator new(outSize, std::nothrow);                   // untested
    return stream.GetBytes(outBuffer, outSize);
}

// ===========================================================================
// The four OUTER wire slots of the create-object pair
//
//   ch2 0x04 CREATESHIP   encode 0x06d97d20 (vtable .rdata:06db3fc8)
//                         decode 0x06d98250 (vtable .rdata:06db3fcc)
//   ch2 0x42 CREATESOLAR  encode 0x06dac7c0
//                         decode 0x06daca80 (vtable .rdata:06db52a4)
//
// These are the packet vtable's +0x04 / +0x08 entries themselves. Each one sets the
// four marshalling dwords up, runs the two-byte routing header hook, calls the shared
// 0x7c header codec above, ships its own tail and reports the byte count. They pass their
// three stack arguments straight through to FUN_06da3720 / FUN_06da4020, which read none.
//
// Same per-direction asymmetry as CHARACTERINFO: encode's first argument is a pointer TO
// the buffer pointer (never written back), decode's IS the buffer; encode's count
// includes the two routing bytes FUN_06da1380 writes, decode's (no-op hook FUN_06da13c0)
// excludes them.
// ===========================================================================
// 0x06d97d20 -- CREATESHIP, packet vtable +0x04.
unsigned int CServerCreateShipPacket::Encode(unsigned char** bufferHolder,
                                                        unsigned int capacity,
                                                        unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    // The two routing bytes; the cursor starts at 2.
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    // Retail DISCARDS the shared header's return value and lets the sticky error stop the
    // first field below.
    RPCEncodeCreateObjectHeader(stream, &m_Wire.header);

    unsigned char flags = 0;
    if (m_Wire.usingTradelane != 0) {                                          // byte test
        flags |= CREATE_SHIP_FLAG_USING_TRADELANE;
    }
    if (m_Wire.ownerPlayer != 0) {                                          // DWORD test
        flags |= CREATE_SHIP_FLAG_OWNER_PLAYER;
    }
    if (m_Wire.markedBy != 0) {                                          // byte test
        flags |= CREATE_SHIP_FLAG_MARKED_BY;
    }
    if (!stream.PutByte(flags)) {
        return stream.GetError();
    }

    // One 12-byte check, then a plain three-dword move (FUN_06d8f510) of a stack copy of
    // packet+0xa0..0xa8, in memory order.
    unsigned char vectorBytes[12];
    memcpy(vectorBytes, &m_Wire.velXBits, sizeof(vectorBytes));
    if (!stream.PutBytes(vectorBytes, sizeof(vectorBytes))) {
        return stream.GetError();
    }
    // m_Wire.throttle * 127.0 (DAT_06db3fd8), ftol, one byte.
    if (!stream.PutQuantized(m_Wire.throttle, CRPCMarshalStream::ORIENTATION_SCALE)) {
        return stream.GetError();
    }
    if (!stream.PutWord(m_Wire.groupNameID)) {
        return stream.GetError();
    }
    if (!stream.PutByte(m_Wire.reputationRank)) {
        return stream.GetError();
    }

    if ((flags & CREATE_SHIP_FLAG_OWNER_PLAYER) != 0) {
        // Only the LOW BYTE of the dword travels; the decoder zero-extends it back.
        if (!stream.PutByte((unsigned char)(m_Wire.ownerPlayer & 0xffu))) {
            return stream.GetError();
        }
        // groupID rides on this branch ONLY; the decoder leaves the packet's zero in place
        // when the bit is clear.
        if (!stream.PutWord(m_Wire.groupID)) {
            return stream.GetError();
        }
        if (!SinglePlayer()) {
            // Retail writes the LOW BYTE of the dword length but copies `length * 2` bytes off
            // the full dword: its own desynchronisation for a name of 128 characters or more;
            // reproduced.
            if (!stream.PutByte((unsigned char)(m_Wire.displayNameLength & 0xffu))) {
                return stream.GetError();
            }
            if (!stream.PutBytes(m_Wire.displayName, m_Wire.displayNameLength * 2u)) {
                return stream.GetError();
            }
        }
    } else if (!SinglePlayer()) {
        if (!RPCPutSizedBlock(stream, m_Wire.nameASize, m_Wire.nameABuffer)) {
            return stream.GetError();
        }
        if (!RPCPutSizedBlock(stream, m_Wire.nameBSize, m_Wire.nameBBuffer)) {
            return stream.GetError();
        }
    }

    // Retail asks SinglePlayer() a second time here (a pure read, so the same answer).
    if (!SinglePlayer()) {
        if (!stream.PutDword(m_Wire.affiliation)) {
            return stream.GetError();
        }
        // The attitude, [-1,+1], * 127.0.
        if (!stream.PutQuantized(m_Wire.attitude, CRPCMarshalStream::ORIENTATION_SCALE)) {
            return stream.GetError();
        }
    }
    *outLength = stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See PacketWireStats.
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

// 0x06d98250 -- CREATESHIP, packet vtable +0x08.
unsigned int CServerCreateShipPacket::Decode(const unsigned char* buffer,
                                                        unsigned int size, unsigned int* outLength) {
    // The buffer pointer is taken with no dereference; the header hook reads nothing.
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // The shared header's return value is discarded, as on the encode side.
    RPCDecodeCreateObjectHeader(stream, &m_Wire.header);

    unsigned char flags = 0;
    if (!stream.GetByte(flags)) {
        return stream.GetError();
    }
    // Both bits store the literal 1, and a clear bit leaves the field alone rather than
    // zeroing it (the packet arrives zeroed).
    if ((flags & CREATE_SHIP_FLAG_USING_TRADELANE) != 0) {
        m_Wire.usingTradelane = 1;
    }
    if ((flags & CREATE_SHIP_FLAG_MARKED_BY) != 0) {
        m_Wire.markedBy = 1;
    }

    // The same three dwords, read back in place.
    if (!stream.GetBytes(&m_Wire.velXBits, 12u)) {
        return stream.GetError();
    }
    // SIGNED * 1/127 (DAT_06db3fe0), which is what makes the byte cover [-1,+1].
    if (!stream.GetQuantizedSigned(m_Wire.throttle,
                                   CRPCMarshalStream::ORIENTATION_INV_SCALE)) {
        return stream.GetError();
    }
    if (!stream.GetWord(m_Wire.groupNameID)) {
        return stream.GetError();
    }
    if (!stream.GetByte(m_Wire.reputationRank)) {
        return stream.GetError();
    }

    if ((flags & CREATE_SHIP_FLAG_OWNER_PLAYER) != 0) {
        unsigned char narrow = 0;
        if (!stream.GetByte(narrow)) {
            return stream.GetError();
        }
        // ZERO-extended into the whole dword.
        m_Wire.ownerPlayer = (unsigned int)narrow;
        if (!stream.GetWord(m_Wire.groupID)) {
            return stream.GetError();
        }
        if (!SinglePlayer()) {
            unsigned char lengthByte = 0;
            if (!stream.GetByte(lengthByte)) {
                return stream.GetError();
            }
            // 06d98461: retail SIGN-extends this count and uses the signed value for the
            // stored length, the untested new(2*n + 2) and the byte run. A byte of 0x80..0xff
            // therefore wraps the cursor backwards past the bound check and copies a wrapped
            // count -- reproduced as it is.
            const unsigned int length = (unsigned int)(int)(signed char)lengthByte;
            m_Wire.displayNameLength = length;
            m_Wire.displayName = static_cast<wchar_t*>(
                ::operator new((length * 2u) + 2u, std::nothrow));
            if (!stream.GetBytes(m_Wire.displayName, length * 2u)) {
                return stream.GetError();
            }
            m_Wire.displayName[length] = L'\0';
        }
    } else if (!SinglePlayer()) {
        if (!RPCGetSizedBlock(stream, m_Wire.nameASize, m_Wire.nameABuffer)) {
            return stream.GetError();
        }
        if (!RPCGetSizedBlock(stream, m_Wire.nameBSize, m_Wire.nameBBuffer)) {
            return stream.GetError();
        }
    }

    if (!SinglePlayer()) {
        if (!stream.GetDword(m_Wire.affiliation)) {
            return stream.GetError();
        }
        // Signed * 1/127, same as m_Wire.throttle.
        if (!stream.GetQuantizedSigned(m_Wire.attitude,
                                       CRPCMarshalStream::ORIENTATION_INV_SCALE)) {
            return stream.GetError();
        }
    }
    *outLength = stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See PacketWireStats.
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}

// 0x06dac7c0 -- CREATESOLAR, packet vtable +0x04. Shorter than CREATESHIP and with NO flag
// byte: its two leading bytes go out unconditionally, and the reputation pair comes BEFORE
// the two name blocks rather than after them.
unsigned int CServerCreateSolarPacket::Encode(unsigned char** bufferHolder,
                                                         unsigned int capacity,
                                                         unsigned int* outLength) {
    CRPCMarshalStream stream(*this, *bufferHolder, capacity);
    stream.PutHeaderUnchecked(RPCPacketHeaderWord(m_PacketID));
    RPCEncodeCreateObjectHeader(stream, &m_Wire.header);
    if (!stream.PutByte(m_Wire.destructible)) {
        return stream.GetError();
    }
    if (!stream.PutByte(m_Wire.markedBy)) {
        return stream.GetError();
    }
    if (!SinglePlayer()) {
        if (!stream.PutDword(m_Wire.affiliation)) {
            return stream.GetError();
        }
        // m_Wire.attitude * 127.0.
        if (!stream.PutQuantized(m_Wire.attitude, CRPCMarshalStream::ORIENTATION_SCALE)) {
            return stream.GetError();
        }
        if (!RPCPutSizedBlock(stream, m_Wire.nameASize, m_Wire.nameABuffer)) {
            return stream.GetError();
        }
        if (!RPCPutSizedBlock(stream, m_Wire.nameBSize, m_Wire.nameBBuffer)) {
            return stream.GetError();
        }
    }
    *outLength = stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See PacketWireStats.
    RPCRecordEncodedPacket(m_PacketID, stream.Length());
    return 0;
}

// 0x06daca80 -- CREATESOLAR, packet vtable +0x08.
unsigned int CServerCreateSolarPacket::Decode(const unsigned char* buffer,
                                                         unsigned int size, unsigned int* outLength) {
    CRPCMarshalStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // The shared header's result is discarded.
    RPCDecodeCreateObjectHeader(stream, &m_Wire.header);
    if (!stream.GetByte(m_Wire.destructible)) {
        return stream.GetError();
    }
    if (!stream.GetByte(m_Wire.markedBy)) {
        return stream.GetError();
    }
    if (!SinglePlayer()) {
        if (!stream.GetDword(m_Wire.affiliation)) {
            return stream.GetError();
        }
        // Signed * 1/127, like every quantized field in these tails (the 255.0 pair belongs
        // to the shared header codec).
        if (!stream.GetQuantizedSigned(m_Wire.attitude,
                                       CRPCMarshalStream::ORIENTATION_INV_SCALE)) {
            return stream.GetError();
        }
        if (!RPCGetSizedBlock(stream, m_Wire.nameASize, m_Wire.nameABuffer)) {
            return stream.GetError();
        }
        if (!RPCGetSizedBlock(stream, m_Wire.nameBSize, m_Wire.nameBBuffer)) {
            return stream.GetError();
        }
    }
    *outLength = stream.Length();
    // Retail runs the byte-statistics tail on the SUCCESS PATH ONLY. See PacketWireStats.
    RPCRecordDecodedPacket(m_PacketID, stream.Length());
    return 0;
}
