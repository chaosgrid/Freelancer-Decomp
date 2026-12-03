// The server packets' part of the wire codec: the registration table of the server packet
// types and the helpers the id ranges share (the 127-scale quantizer, the hardpoint dictionary,
// the create-object block of CREATESHIP and CREATESOLAR). Compiled into both RemoteClient.dll
// and RemoteServer.dll. Declared in ServerChannelCodecs.h.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "ServerChannelCodecs.h"
#include "ServerChannelCodecs01To1F.h"
#include "ServerChannelCodecs20To3F.h"
#include "ServerChannelCodecs40To5B.h"
#include "Server/CreateInfo.h" // CEqObjCreateInfo (fill / read)
#include <map>
#include <new>
#include <string>

// ===== shared SERVER helpers =====
// The 127-scale quantizer and its inverse (e.g. CREATEGUIDED 0x37, RC 06b5c4bf / RS 06bef98f).
// The two doubles are RC 06b6c1e0 / 06b6c1e8, RS 06c0df40 / 06c0df48.
static const double RPC_SERVER_SCALE_127 = 127.0;
static const double RPC_SERVER_INVERSE_127 = 1.0 / 127.0;

// float * double 127.0, truncated to 64 bits (MSVCRT _ftol; here __ftol2), low byte.
unsigned char RPCServerQuantize127(const float* value) {
    return (unsigned char)(__int64)(*value * RPC_SERVER_SCALE_127);
}

void RPCServerExpand127(unsigned char encoded, float* value) {
    const int quantized = (signed char)encoded;
    *value = (float)(quantized * RPC_SERVER_INVERSE_127);
}

// --- create-object block: 0x04 CREATESHIP and 0x42 CREATESOLAR ---
// Addresses are RS unless marked; the RC encoder 06b50e50 is identical to RS 06c08640, the RC
// decoder 06b51750 differs only in the room checks and null tests the comments name.

// The two doubles behind the 255-scale health bytes: RS 06c0e270 (255.0) and
// 06c0e660 (1/255).
static const double RPC_SERVER_SCALE_255 = 255.0;
static const double RPC_SERVER_INVERSE_255 = 1.0 / 255.0;

// float * double 255.0, truncating _ftol, low byte (equipment health 06c08bb8, collision health
// 06c08e01).
static unsigned char RPCServerQuantize255(const float* value) {
    return (unsigned char)(__int64)(*value * RPC_SERVER_SCALE_255);
}

// The byte ZERO-extended, times double 1/255, stored as float (06c09446, 06c09724).
static void RPCServerExpand255(unsigned char encoded, float* value) {
    const int widened = (int)encoded;
    *value = static_cast<float>(widened * RPC_SERVER_INVERSE_255);
}

// 06c089bc, the hull byte: the int hit points are rounded to a float before the divide by
// GetArchMaxHitPts (widened to double, exact), then * 255.0, _ftol, low byte. A zero maximum
// divides to an infinity whose _ftol result (0x8000000000000000) has a low byte of 0, as in retail.
static unsigned char RPCServerQuantizeHull(int hitPts, unsigned int archetypeID) {
    const float points = (float)hitPts;
    const int maxHitPts = Archetype::GetArchMaxHitPts(archetypeID);
    return (unsigned char)(
        (__int64)(points / (double)maxHitPts * RPC_SERVER_SCALE_255));
}

// 06c0928a, the inverse: max * (zero-extended byte * 1/255), _ftol; the low dword is stored.
static int RPCServerExpandHull(unsigned char encoded, unsigned int archetypeID) {
    const int maxHitPts = Archetype::GetArchMaxHitPts(archetypeID);
    const int widened = (int)encoded;
    return (int)(__int64)(maxHitPts * (widened * RPC_SERVER_INVERSE_255));
}

// The hardpoint dictionary. Names: RC .data:06b73708, RS .data:06c13700 (42 entries,
// null-terminated, identical in both DLLs). The map is RC/RS .data's CRT-initialised
// std::map<std::string,int> (RS 06c13bbc), the count RC 06b73f48 / RS 06c13bd0.
static const char* const g_RPCServerHardpointNames[] = {
    "HpCM01", "HpCargo01", "HpCargo02", "HpContrail01", "HpContrail02",
    "HpDockLight01", "HpDockLight02", "HpDockLight03", "HpHeadlight", "HpMine01",
    "HpRunningLight01", "HpRunningLight02", "HpRunningLight03", "HpRunningLight04",
    "HpRunningLight05", "HpRunningLight06", "HpRunningLight07", "HpRunningLight10",
    "HpRunningLight11", "HpRunningLight12", "HpRunningLight13", "HpShield01",
    "HpThruster01", "HpTurret01", "HpTurret02", "HpTurret03", "HpTurret04", "HpTurret05",
    "HpTurret06", "HpTurret07", "HpTurret08", "HpTurret09", "HpTurret_U1_01",
    "HpTurret_U1_02", "HpTurret_U1_03", "HpTurret_U1_04", "HpTurret_U1_05",
    "HpTurret_U3_01", "HpWeapon01", "HpWeapon02", "HpWeapon03", "HpWeapon04",
    nullptr
};
static std::map<std::string, int> g_RPCServerHardpointMap;
static unsigned int g_RPCServerHardpointCount = 0;

// RC 06b4fee0 / RS 06bed590. Codes start at 1.
void RPCServerBuildHardpointDictionary() {
    g_RPCServerHardpointCount = 0;
    int code = 1;
    for (const char* const* entry = &g_RPCServerHardpointNames[0]; *entry != nullptr; ++entry) {
        g_RPCServerHardpointMap[std::string(*entry)] = code;
        ++code;
        ++g_RPCServerHardpointCount;
    }
}

// RC 06b50040 / RS 06bed6f0. The caller keeps the low byte.
static int RPCServerHardpointNameToCode(const char* name) {
    std::map<std::string, int>::const_iterator it =
        g_RPCServerHardpointMap.find(std::string(name));
    if (it == g_RPCServerHardpointMap.end()) return 0;
    return it->second;
}

// RC 06b50140 / RS 06bed7f0.
static const char* RPCServerHardpointCodeToName(unsigned int code) {
    if (code == 0) return nullptr;
    if (code > g_RPCServerHardpointCount) return nullptr;
    return g_RPCServerHardpointNames[code - 1];
}

RPCServerCreateObjectFields::RPCServerCreateObjectFields()
    : objID(0), archetypeID(0), dockingBaseID(0), vibeGroupID(0), voiceID(0), hitPts(0),
      loadoutID(0) {
    position = {0.0f, 0.0f, 0.0f};
    orientation.w = 1.0f;
    orientation.x = 0.0f;
    orientation.y = 0.0f;
    orientation.z = 0.0f;
}

// 06c08ac0, one record; the node's record is used untested.
static bool RPCServerEncodeCreateObjectEquip(RPCWireStream& stream,
    const RPCServerEquipRecord* record) {
    unsigned char flags = 0;
    if (record->equipped != 0) flags = EQUIP_RECORD_EQUIPPED;
    if (record->mission != 0) flags |= EQUIP_RECORD_MISSION;
    if (record->count > 0xff) flags |= EQUIP_RECORD_WIDE_COUNT;             // signed
    if (record->id > 0xffu) flags |= EQUIP_RECORD_WIDE_ID;                  // unsigned
    unsigned char code = 0;
    if (record->hardpoint == nullptr) {
        flags |= EQUIP_RECORD_NO_HARDPOINT;
    } else {
        code = (unsigned char)RPCServerHardpointNameToCode(record->hardpoint);
        if (code == 0) flags |= EQUIP_RECORD_HARDPOINT_TEXT;
    }
    if (record->count == 1) flags |= EQUIP_RECORD_UNIT_COUNT;
    // float vs double 1.0 (06c0bab0): only an ordered equal sets the bit.
    if ((double)record->health == 1.0) flags |= EQUIP_RECORD_FULL_HEALTH;
    if (!stream.Put(&flags, 1)) return false;
    if ((flags & EQUIP_RECORD_UNIT_COUNT) == 0) {
        if ((flags & EQUIP_RECORD_WIDE_COUNT) != 0) {
            if (!stream.Put(&record->count, 4)) return false;
        } else {
            const unsigned char narrow = (unsigned char)(
                (unsigned int)record->count & 0xff);
            if (!stream.Put(&narrow, 1)) return false;
        }
    }
    if ((flags & EQUIP_RECORD_FULL_HEALTH) == 0) {
        const unsigned char health = RPCServerQuantize255(&record->health);   // before the check
        if (!stream.Put(&health, 1)) return false;
    }
    const unsigned short smallArch = Archetype::LargeIDToSmallID(record->archID);
    if (!stream.Put(&smallArch, 2)) return false;
    if ((flags & EQUIP_RECORD_WIDE_ID) != 0) {
        if (!stream.Put(&record->id, 2)) return false;
    } else {
        const unsigned char narrow = (unsigned char)(record->id & 0xff);
        if (!stream.Put(&narrow, 1)) return false;
    }
    if ((flags & EQUIP_RECORD_NO_HARDPOINT) != 0) return true;
    if ((flags & EQUIP_RECORD_HARDPOINT_TEXT) != 0) {
        // Retail sends the LOW BYTE of the size, then copies the whole word's worth.
        const unsigned char length = (unsigned char)(record->hardpointSize & 0xff);
        if (!stream.Put(&length, 1)) return false;
        return stream.PutBlock(record->hardpoint, record->hardpointSize);
    }
    return stream.Put(&code, 1);
}

// RC 06b50e50 / RS 06c08640.
unsigned int CDAPacket::EncodeCreateObject(RPCWireStream& stream,
    const RPCServerCreateObjectFields& fields) {
    if (!stream.Put(&fields.objID, 4)) return PACKET_ENCODE_OVERFLOW;
    // The archetype is narrowed before its two bytes are checked.
    const unsigned short smallArch = Archetype::LargeIDToSmallID(fields.archetypeID);
    if (!stream.Put(&smallArch, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&fields.dockingBaseID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&fields.vibeGroupID, 4)) return PACKET_ENCODE_OVERFLOW;
    // +0x34 goes out before +0x30; +0x38 / +0x3c never travel.
    if (!stream.Put(&fields.costume.body, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&fields.costume.head, 4)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char idCount = (unsigned char)(
        (unsigned int)fields.costume.count & 0xff);
    if (!stream.Put(&idCount, 1)) return PACKET_ENCODE_OVERFLOW;
    // m_Count dwords as one m_Count << 2 byte block.
    if (!stream.PutBlock(fields.costume.ids,
            (unsigned int)fields.costume.count << 2))
        return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&fields.voiceID, 4)) return PACKET_ENCODE_OVERFLOW;
    // One 12-byte check, then an integer copy.
    if (!stream.Put(&fields.position, 12)) return PACKET_ENCODE_OVERFLOW;
    // All four bytes are computed first, x, y, z, w (memory order is w first), and only then
    // checked and written one by one.
    const unsigned char quatX = RPCServerQuantize127(&fields.orientation.x);
    const unsigned char quatY = RPCServerQuantize127(&fields.orientation.y);
    const unsigned char quatZ = RPCServerQuantize127(&fields.orientation.z);
    const unsigned char quatW = RPCServerQuantize127(&fields.orientation.w);
    if (!stream.Put(&quatX, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&quatY, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&quatZ, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&quatW, 1)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char hull = RPCServerQuantizeHull(fields.hitPts, fields.archetypeID);
    if (!stream.Put(&hull, 1)) return PACKET_ENCODE_OVERFLOW;
    if (SinglePlayer()) {
        if (!stream.Put(&fields.loadoutID, 4)) return PACKET_ENCODE_OVERFLOW;
    }
    // A null equipment list ships a zero word.
    const std::list<RPCServerEquipRecord*>* records = fields.equipment.m_Records;
    if (records == nullptr) {
        const unsigned short none = 0;
        if (!stream.Put(&none, 2)) return PACKET_ENCODE_OVERFLOW;
    } else {
        const unsigned short count = (unsigned short)(records->size() & 0xffff);
        if (!stream.Put(&count, 2)) return PACKET_ENCODE_OVERFLOW;
        for (std::list<RPCServerEquipRecord*>::const_iterator it = records->begin();
             it != records->end(); ++it) {
            if (!RPCServerEncodeCreateObjectEquip(stream, *it)) return PACKET_ENCODE_OVERFLOW;
        }
    }
    // Collision groups: low byte of the count, then per node the Id's low byte and a 255-scale
    // health byte.
    const unsigned char groupCount =
        (unsigned char)(fields.collisionGroups.size() & 0xff);
    if (!stream.Put(&groupCount, 1)) return PACKET_ENCODE_OVERFLOW;
    for (std::list<CollisionGroupDesc>::const_iterator group = fields.collisionGroups.begin();
         group != fields.collisionGroups.end(); ++group) {
        const unsigned char groupID = (unsigned char)(group->id & 0xff);
        if (!stream.Put(&groupID, 1)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char health = RPCServerQuantize255(&group->health);
        if (!stream.Put(&health, 1)) return PACKET_ENCODE_OVERFLOW;
    }
    if (!SinglePlayer()) return 0;
    // The damage list only travels in single player; HitPts goes through x87.
    const unsigned int damageCount = (unsigned int)fields.damage.m_Entries.size();
    if (!stream.Put(&damageCount, 4)) return PACKET_ENCODE_OVERFLOW;
    for (std::list<DamageEntry>::const_iterator entry = fields.damage.m_Entries.begin();
         entry != fields.damage.m_Entries.end(); ++entry) {
        if (!stream.Put(&entry->m_SubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&entry->m_Fate, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutFloat(entry->m_HitPts)) return PACKET_ENCODE_OVERFLOW;
    }
    return 0;
}

// 06c09341, one record into the zeroed 0x18 block. Returns 0, the stream error, or (RC) 5
// when the hardpoint text allocation fails.
static unsigned int RPCServerDecodeCreateObjectEquip(CDAPacket& packet,
    RPCWireStream& stream, RPCServerEquipRecord* record) {
    unsigned char flags = 0;
    if (!stream.Get(&flags, 1)) return packet.m_MarshalError;
    record->mission = (unsigned char)((flags >> 1) & 1);
    record->equipped = (unsigned char)(flags & 1);
    if ((flags & EQUIP_RECORD_UNIT_COUNT) != 0) {
        record->count = 1;
    } else if ((flags & EQUIP_RECORD_WIDE_COUNT) != 0) {
        if (!stream.Get(&record->count, 4)) return packet.m_MarshalError;
    } else {
        unsigned char narrow = 0;
        if (!stream.Get(&narrow, 1)) return packet.m_MarshalError;
        record->count = (int)narrow;
    }
    if ((flags & EQUIP_RECORD_FULL_HEALTH) != 0) {
        record->health = 1.0f;
    } else {
        unsigned char health = 0;
        if (!stream.Get(&health, 1)) return packet.m_MarshalError;
        RPCServerExpand255(health, &record->health);
    }
    unsigned short smallArch = 0;
    if (!stream.Get(&smallArch, 2)) return packet.m_MarshalError;
    record->archID = Archetype::SmallIDToLargeID(smallArch);
    if ((flags & EQUIP_RECORD_WIDE_ID) != 0) {
        if (!stream.Get(&record->id, 2)) return packet.m_MarshalError;
    } else {
        unsigned char narrow = 0;
        if (!stream.Get(&narrow, 1)) return packet.m_MarshalError;
        record->id = (unsigned short)narrow;
    }
    if ((flags & EQUIP_RECORD_NO_HARDPOINT) != 0) {
        record->hardpointSize = 0;
        record->hardpoint = nullptr;
        return 0;
    }
    if ((flags & EQUIP_RECORD_HARDPOINT_TEXT) != 0) {
        unsigned char length = 0;
        if (!stream.Get(&length, 1)) return packet.m_MarshalError;
        record->hardpointSize = (unsigned short)length;
        if (record->hardpointSize == 0) return 0;
        // RC 06b51d95: the run is checked first (not committed); a failed allocation returns 5.
        // RS allocates before the check in retail and has no null test. The port tests the room
        // before allocating.
        if (!RPCWireFits(packet, record->hardpointSize)) packet.m_MarshalError = PACKET_DECODE_OVERRUN;
        if (packet.m_MarshalError != 0) return packet.m_MarshalError;
        record->hardpoint = static_cast<char*>(
            ::operator new(record->hardpointSize, std::nothrow));
        if (record->hardpoint == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(record->hardpoint, record->hardpointSize)) return packet.m_MarshalError;
        // StringAlloc (RPCServerCreateObjectRead, Common 06333ca0) copies the hardpoint to its
        // terminator; retail stores the bytes without looking for one. The port fails a hardpoint
        // whose last byte is not 0.
        if (record->hardpoint[record->hardpointSize - 1] != '\0') {
            packet.m_MarshalError = PACKET_DECODE_OVERRUN;
            return packet.m_MarshalError;
        }
        return 0;
    }
    unsigned char code = 0;
    if (!stream.Get(&code, 1)) return packet.m_MarshalError;
    // An unknown code leaves the record without a hardpoint.
    const char* name = RPCServerHardpointCodeToName((unsigned int)code);
    if (name == nullptr) return 0;
    // strlen + 1 as a word, a bare operator new of that word.
    record->hardpointSize = (unsigned short)(std::strlen(name) + 1);
    record->hardpoint = static_cast<char*>(
        ::operator new((unsigned int)record->hardpointSize, std::nothrow));
    const char* text = name;
    char* out = record->hardpoint;
    char value;
    do {
        value = *text++;
        *out++ = value;
    } while (value != '\0');
    return 0;
}

// RC 06b51750 / RS 06c08f40. A failed read returns at once; retail leaks the record being
// decoded, the port links it first so the packet frees it.
unsigned int CDAPacket::DecodeCreateObject(RPCWireStream& stream,
    RPCServerCreateObjectFields& fields) {
    if (!stream.Get(&fields.objID, 4)) return m_MarshalError;
    unsigned short smallArch = 0;
    if (!stream.Get(&smallArch, 2)) return m_MarshalError;
    fields.archetypeID = Archetype::SmallIDToLargeID(smallArch);
    if (!stream.Get(&fields.dockingBaseID, 4)) return m_MarshalError;
    if (!stream.Get(&fields.vibeGroupID, 4)) return m_MarshalError;
    if (!stream.Get(&fields.costume.body, 4)) return m_MarshalError;
    if (!stream.Get(&fields.costume.head, 4)) return m_MarshalError;
    fields.costume.leftHand = 0;
    fields.costume.rightHand = 0;
    unsigned char idCount = 0;
    if (!stream.Get(&idCount, 1)) return m_MarshalError;
    // The RS reader copies m_Count ids into CEqObjCreateInfo::CostumeAccessory[8] with no bound
    // (RS 06bd52f1..06bd5302). The port fails a count above the eight slots; the sticky error
    // stops the caller's next field.
    if (idCount > RPC_COSTUME_ACCESSORY_SLOTS) {
        m_MarshalError = PACKET_DECODE_OVERRUN;
        return m_MarshalError;
    }
    fields.costume.count = (int)idCount;
    if (fields.costume.count != 0) {
        const unsigned int bytes = (unsigned int)fields.costume.count << 2;
        // RC 06b518bd: the run is checked first (not committed); a failed allocation returns 5.
        // RS allocates before the check in retail and has no null test. The port tests the room
        // before allocating.
        if (!RPCWireFits(*this, bytes)) m_MarshalError = PACKET_DECODE_OVERRUN;
        if (m_MarshalError != 0) return m_MarshalError;
        fields.costume.ids = static_cast<unsigned int*>(::operator new(bytes, std::nothrow));
        if (fields.costume.ids == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(fields.costume.ids, bytes)) return m_MarshalError;
    }
    if (!stream.Get(&fields.voiceID, 4)) return m_MarshalError;
    // One 12-byte check, then an integer copy (06bda4c0).
    if (!stream.Get(&fields.position, 12)) return m_MarshalError;
    // The four bytes are read first, then sign-extended and stored x, y, z, w.
    unsigned char quatX = 0;
    unsigned char quatY = 0;
    unsigned char quatZ = 0;
    unsigned char quatW = 0;
    if (!stream.Get(&quatX, 1)) return m_MarshalError;
    if (!stream.Get(&quatY, 1)) return m_MarshalError;
    if (!stream.Get(&quatZ, 1)) return m_MarshalError;
    if (!stream.Get(&quatW, 1)) return m_MarshalError;
    RPCServerExpand127(quatX, &fields.orientation.x);
    RPCServerExpand127(quatY, &fields.orientation.y);
    RPCServerExpand127(quatZ, &fields.orientation.z);
    RPCServerExpand127(quatW, &fields.orientation.w);
    unsigned char hull = 0;
    if (!stream.Get(&hull, 1)) return m_MarshalError;
    fields.hitPts = RPCServerExpandHull(hull, fields.archetypeID);
    if (SinglePlayer()) {
        if (!stream.Get(&fields.loadoutID, 4)) return m_MarshalError;
    }
    unsigned short equipCount = 0;
    if (!stream.Get(&equipCount, 2)) return m_MarshalError;
    // The counter lives in the stack slot the collision loop below copies from.
    unsigned int equipIndex = 0;
    for (; (unsigned short)equipIndex < equipCount; ++equipIndex) {
        // A null record skips every read.
        RPCServerEquipRecord* record = static_cast<RPCServerEquipRecord*>(
            ::operator new(sizeof(RPCServerEquipRecord), std::nothrow));
        if (record == nullptr) continue;
        record->archID = 0;
        record->count = 0;
        record->health = 0.0f;
        record->id = 0;
        record->equipped = 0;
        record->mission = 0;
        record->hardpointSize = 0;
        record->hardpoint = nullptr;
        // Retail links the record after its fields and leaks it when one fails; the port links
        // it first, so the packet frees it.
        fields.equipment.PushBack(record);
        const unsigned int error = RPCServerDecodeCreateObjectEquip(*this, stream, record);
        if (error != 0) return error;
    }
    unsigned char groupCount = 0;
    if (!stream.Get(&groupCount, 1)) return m_MarshalError;
    for (unsigned int group = 0; group < (unsigned int)groupCount; ++group) {
        // The node is linked first; its value is the stack pair {equipment counter, residue}
        // (06bd59e0). The Id word is overwritten below and the counter's high word is 0; the
        // residue is overwritten by the health read or the packet fails, so 0 here is exact.
        CollisionGroupDesc value;
        value.id = (unsigned short)(equipIndex & 0xffff);
        value.Pad02 = (unsigned short)(equipIndex >> 16);
        value.health = 0.0f;
        fields.collisionGroups.push_back(value);
        CollisionGroupDesc& linked = fields.collisionGroups.back();
        unsigned char groupID = 0;
        if (!stream.Get(&groupID, 1)) return m_MarshalError;
        linked.id = (unsigned short)groupID;
        unsigned char health = 0;
        if (!stream.Get(&health, 1)) return m_MarshalError;
        RPCServerExpand255(health, &linked.health);
    }
    if (!SinglePlayer()) return 0;
    unsigned int damageCount = 0;
    if (!stream.Get(&damageCount, 4)) return m_MarshalError;
    for (unsigned int index = 0; index < damageCount; ++index) {
        // The seeded entry is linked and counted before the reads fill it in place.
        DamageEntry value;
        value.m_SubObjID = SUBOBJ_ID_NONE;
        value.m_HitPts = -1.0f;
        value.m_Fate = DamageEntry::SubObjFate::NONE;
        fields.damage.m_Entries.push_back(value);
        ++fields.damage.m_Count;
        DamageEntry& linked = fields.damage.m_Entries.back();
        if (!stream.Get(&linked.m_SubObjID, 2)) return m_MarshalError;
        if (!stream.Get(&linked.m_Fate, 4)) return m_MarshalError;
        if (!stream.Get(&linked.m_HitPts, 4)) return m_MarshalError;     // integer move
    }
    return 0;
}

// RC 06b382f0 (__cdecl). Every store is an integer move except the equipment records' health
// (x87 inside the record builder).
void RPCServerCreateObjectFill(const CEqObjCreateInfo* info,
    RPCServerCreateObjectFields* fields) {
    fields->objID = info->m_ObjID;
    fields->archetypeID = info->m_ArchetypeNickname;
    fields->dockingBaseID = info->m_DockingBaseID;
    fields->vibeGroupID = info->m_VibeGroupID;
    fields->voiceID = info->m_VoiceID;
    fields->hitPts = info->m_HitPts;
    fields->loadoutID = info->m_LoadoutID;
    fields->costume.head = info->m_CostumeHead;
    fields->costume.body = info->m_CostumeBody;
    fields->costume.leftHand = info->m_CostumeLeftHand;
    fields->costume.rightHand = info->m_CostumeRightHand;
    fields->costume.count = info->m_CostumeAccessoryCount;
    // A bare operator new of CostumeAccessoryCount << 2, stored untested; the copy (signed, count >
    // 0) is not bounded by the eight slots: reproduced on purpose.
    fields->costume.ids = static_cast<unsigned int*>(::operator new(
        (unsigned int)info->m_CostumeAccessoryCount << 2, std::nothrow));
    const unsigned int* accessories = &info->m_CostumeAccessory[0];
    for (int index = 0; index < info->m_CostumeAccessoryCount; ++index) {
        fields->costume.ids[index] = accessories[index];
    }
    std::memcpy(&fields->position, &info->m_Position, sizeof(fields->position));
    std::memcpy(&fields->orientation, &info->m_Orientation, sizeof(fields->orientation));
    // The record builder RC 06b38210 inlined with all = true.
    RPCServerEquipHandleFromVector(&info->m_Equipment, &fields->equipment, true);
    fields->collisionGroups = info->m_CollisionGroups;
    fields->damage = info->m_Damage;
}

// Common's VC6 vector<EquipDesc>::insert(end, 1, value) as RS 06bd5398 calls it:
// without room, a block of size + max(size, 1) elements, the old elements and the
// new one copy-constructed into it, the old block freed; otherwise one copy at end.
static void RPCServerEquipDescVectorInsertEnd(EquipDescVector* vector, const EquipDesc& value) {
    if ((unsigned int)(vector->m_Cap - vector->m_End) < 1) {
        const unsigned int size = (vector->m_Begin == nullptr)
            ? 0 : (unsigned int)(vector->m_End - vector->m_Begin);
        const unsigned int capacity = size + ((1 < size) ? size : 1);
        EquipDesc* block = static_cast<EquipDesc*>(
            ::operator new(sizeof(EquipDesc) * capacity, std::nothrow));
        EquipDesc* out = block;
        for (EquipDesc* in = vector->m_Begin; in != vector->m_End; ++in, ++out) {
            new (out) EquipDesc(*in);
        }
        new (out) EquipDesc(value);
        ::operator delete(vector->m_Begin);
        vector->m_Cap = block + capacity;
        vector->m_End = block + size + 1;
        vector->m_Begin = block;
        return;
    }
    new (vector->m_End) EquipDesc(value);
    ++vector->m_End;
}

// RS 06bd52a0 (__cdecl).
void RPCServerCreateObjectRead(const RPCServerCreateObjectFields* fields,
    CEqObjCreateInfo* info) {
    info->m_ObjID = fields->objID;
    info->m_ArchetypeNickname = fields->archetypeID;
    info->m_DockingBaseID = fields->dockingBaseID;
    info->m_CostumeBody = fields->costume.body;
    info->m_CostumeHead = fields->costume.head;
    info->m_CostumeRightHand = fields->costume.rightHand;
    info->m_CostumeLeftHand = fields->costume.leftHand;
    info->m_CostumeAccessoryCount = fields->costume.count;
    // A signed count > 0, then an unsigned loop that re-reads the packet's count; not bounded
    // by the eight slots; the decoder admits at most eight.
    if (fields->costume.count > 0) {
        unsigned int* accessories = &info->m_CostumeAccessory[0];
        for (unsigned int index = 0; index < (unsigned int)fields->costume.count;
             ++index) {
            accessories[index] = fields->costume.ids[index];
        }
    }
    info->m_VibeGroupID = fields->vibeGroupID;
    info->m_VoiceID = fields->voiceID;
    info->m_HitPts = fields->hitPts;
    info->m_LoadoutID = fields->loadoutID;
    // Retail moves the position through x87 (load z, y, x; store x, y, z); fields and info are
    // different objects.
    info->m_Position.x = fields->position.x;
    info->m_Position.y = fields->position.y;
    info->m_Position.z = fields->position.z;
    // An identity quaternion is built in place, then overwritten with integer moves.
    info->m_Orientation.w = 1.0f;
    info->m_Orientation.z = 0.0f;
    info->m_Orientation.y = 0.0f;
    info->m_Orientation.x = 0.0f;
    std::memcpy(&info->m_Orientation, &fields->orientation, sizeof(info->m_Orientation));
    // Per record (used untested) a default EquipDesc is appended and filled through Common's
    // setters in this order.
    const std::list<RPCServerEquipRecord*>* records = fields->equipment.m_Records;
    if (records != nullptr) {
        for (std::list<RPCServerEquipRecord*>::const_iterator it = records->begin();
             it != records->end(); ++it) {
            const RPCServerEquipRecord* record = *it;
            const EquipDesc blank;
            RPCServerEquipDescVectorInsertEnd(&info->m_Equipment, blank);
            EquipDesc* slot = info->m_Equipment.m_End - 1;
            slot->SetArchID(record->archID);
            slot->SetCount(record->count);
            slot->SetID(record->id);
            slot->SetEquipped(record->equipped);                           // raw byte
            slot->SetStatus(record->health);
            if (record->hardpointSize > 0) {
                CacheString hardpoint;
                hardpoint.m_Value = StringAlloc(record->hardpoint, false);
                slot->SetHardpoint(hardpoint);
            } else {
                slot->MakeInternal();
            }
        }
    }
    info->m_CollisionGroups = fields->collisionGroups;
    info->m_Damage = fields->damage;
}
// ===== end shared SERVER helpers =====

// RC 06b49675 / RS 06be4135: the same table in both images. Native registration order;
// every RegisterType result is ignored.
int RPCRegisterServerPackets(CPacketFactory* packetFactory) {
    if (packetFactory == nullptr) {
        return 4;
    }
    packetFactory->RegisterType(FLPACKET_SERVER_CONNECTRESPONSE, "FLPACKET_SERVER_CONNECTRESPONSE", &CConnectResponsePacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_LOGINRESPONSE, "FLPACKET_SERVER_LOGINRESPONSE", &CLoginResponsePacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_DAMAGEOBJECT, "FLPACKET_SERVER_DAMAGEOBJECT",
        &CDAPDamageSpaceObj::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_DESTROYOBJECT, "FLPACKET_SERVER_DESTROYOBJECT",
        &CServerDestroyObjectPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_CREATESHIP, "FLPACKET_SERVER_CREATESHIP", &CServerCreateShipPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_REQUEST_RETURNED, "FLPACKET_SERVER_REQUEST_RETURNED",
        &CServerRequestReturnedPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_CHARACTERINFO, "FLPACKET_SERVER_CHARACTERINFO",
        &CDAPCharacterInfo::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_LAUNCH, "FLPACKET_SERVER_LAUNCH", &CServerLaunchPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_CHARSELECTVERIFIED, "FLPACKET_SERVER_CHARSELECTVERIFIED",
        &CServerCharSelectVerifiedPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_ACTIVATEOBJECT, "FLPACKET_SERVER_ACTIVATEOBJECT",
        &CServerActivateObjectPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_LAND, "FLPACKET_SERVER_LAND", &CServerLandPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST, "FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST",
        &CServerGFCompleteNewsBroadcastListPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST, "FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST",
        &CServerGFCompleteMissionComputerListPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_GFCOMPLETECHARLIST, "FLPACKET_SERVER_GFCOMPLETECHARLIST",
        &CServerGFCompleteCharListPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST, "FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST",
        &CServerGFCompleteScriptBehaviorListPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST, "FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST",
        &CServerGFCompleteAmbientScriptListPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SYSTEM_SWITCH_OUT, "FLPACKET_SERVER_SYSTEM_SWITCH_OUT",
        &CServerSystemSwitchOutPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SYSTEM_SWITCH_IN, "FLPACKET_SERVER_SYSTEM_SWITCH_IN",
        &CServerSystemSwitchInPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SETSHIPARCH, "FLPACKET_SERVER_SETSHIPARCH", &CSetShipArchPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SETEQUIPMENT, "FLPACKET_SERVER_SETEQUIPMENT",
        &CServerSetEquipmentPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SETCARGO, "FLPACKET_SERVER_SETCARGO", &CServerSetCargoPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_REQUESTCREATESHIPRESP, "FLPACKET_SERVER_REQUESTCREATESHIPRESP",
        &CServerRequestCreateShipRespPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SETSTARTROOM, "FLPACKET_SERVER_SETSTARTROOM",
        &CServerSetStartRoomPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_GFDESTROYCHARACTER, "FLPACKET_SERVER_GFDESTROYCHARACTER",
        &CServerGFDestroyCharacterPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_GFDESTROYNEWSBROADCAST, "FLPACKET_SERVER_GFDESTROYNEWSBROADCAST",
        &CServerGFDestroyNewsBroadcastPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER, "FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER",
        &CServerGFDestroyMissionComputerPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR, "FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR",
        &CServerGFDestroyScriptBehaviorPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT, "FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT",
        &CServerGFDestroyAmbientScriptPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_GFSCRIPTBEHAVIOR, "FLPACKET_SERVER_GFSCRIPTBEHAVIOR",
        &CServerGFScriptBehaviorPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT, "FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT",
        &CServerGFUpdateAmbientScriptPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_MISSIONSAVEA, "FLPACKET_SERVER_MISSIONSAVEA",
        &CServerMissionSaveAPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER, "FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER",
        &CServerGFUpdateMissionComputerPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_GFUPDATENEWSBROADCAST, "FLPACKET_SERVER_GFUPDATENEWSBROADCAST",
        &CServerGFUpdateNewsBroadcastPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE, "FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE",
        &CServerGFMissionVendorAcceptancePacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY, "FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY",
        &CServerGFMissionVendorWhyEmptyPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_GFUPDATECHAR, "FLPACKET_SERVER_GFUPDATECHAR",
        &CServerGFUpdateCharPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_CREATELOOT, "FLPACKET_SERVER_CREATELOOT", &CServerCreateLootPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SETREPUTATION, "FLPACKET_SERVER_SETREPUTATION",
        &CServerSetReputationPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_ADJUSTATTITUDE, "FLPACKET_SERVER_ADJUSTATTITUDE",
        &CServerAdjustAttitudePacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SETGROUPFEELINGS, "FLPACKET_SERVER_SETGROUPFEELINGS",
        &CServerSetGroupFeelingsPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_CREATEMINE, "FLPACKET_SERVER_CREATEMINE", &CServerCreateMinePacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_CREATECOUNTER, "FLPACKET_SERVER_CREATECOUNTER",
        &CServerCreateCounterPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_EXPLODEASTEROIDMINE, "FLPACKET_SERVER_EXPLODEASTEROIDMINE",
        &CServerExplodeAsteroidMinePacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_LOADHINT, "FLPACKET_SERVER_LOADHINT", &CServerLoadHintPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SETDIRECTIVE, "FLPACKET_SERVER_SETDIRECTIVE",
        &CServerSetDirectivePacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_CREATEGUIDED, "FLPACKET_SERVER_CREATEGUIDED",
        &CServerCreateGuidedPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_ITEMTRACTORED, "FLPACKET_SERVER_ITEMTRACTORED",
        &CServerItemTractoredPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SETREMOVEITEM, "FLPACKET_SERVER_SETREMOVEITEM",
        &CServerSetRemoveItemPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SETADDITEM, "FLPACKET_SERVER_SETADDITEM", &CServerSetAddItemPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SETCASH, "FLPACKET_SERVER_SETCASH", &CServerSetCashPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_REQUESTSPACESCRIPT, "FLPACKET_SERVER_REQUESTSPACESCRIPT",
        &CServerRequestSpaceScriptPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE, "FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE",
        &CServerSetMissionObjectiveStatePacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_CFGINTERFACENOTIFICATION, "FLPACKET_SERVER_CFGINTERFACENOTIFICATION",
        &CServerCfgInterfaceNotificationPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_MARKOBJ, "FLPACKET_SERVER_MARKOBJ", &CServerMarkObjPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SETMISSIONOBJECTIVES, "FLPACKET_SERVER_SETMISSIONOBJECTIVES",
        &CServerSetMissionObjectivesPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE, "FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE",
        &CServerReplaceMissionObjectivePacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SET_STORY_CUE, "FLPACKET_SERVER_SET_STORY_CUE",
        &CServerSetStoryCuePacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SET_CAMERA, "FLPACKET_SERVER_SET_CAMERA", &CServerSetCameraPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_REVERT_CAMERA, "FLPACKET_SERVER_REVERT_CAMERA",
        &CServerRevertCameraPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SET_MISSION_MESSAGE, "FLPACKET_SERVER_SET_MISSION_MESSAGE",
        &CServerSetMissionMessagePacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_REPAIROBJECT, "FLPACKET_SERVER_REPAIROBJECT",
        &CServerRepairObjectPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SETNUMKILLS, "FLPACKET_SERVER_SETNUMKILLS", &CServerSetNumKillsPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SETMISSIONSUCCESSES, "FLPACKET_SERVER_SETMISSIONSUCCESSES",
        &CServerSetMissionSuccessesPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SETMISSIONFAILURES, "FLPACKET_SERVER_SETMISSIONFAILURES",
        &CServerSetMissionFailuresPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_BURNFUSE, "FLPACKET_SERVER_BURNFUSE", &CServerBurnFusePacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_CREATESOLAR, "FLPACKET_SERVER_CREATESOLAR", &CServerCreateSolarPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SETCOLLISIONGROUPS, "FLPACKET_SERVER_SETCOLLISIONGROUPS",
        &CServerSetCollisionGroupsPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SETHULLSTATUS, "FLPACKET_SERVER_SETHULLSTATUS", &CSetHullStatusPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SETGUIDEDTARGET, "FLPACKET_SERVER_SETGUIDEDTARGET",
        &CServerSetGuidedTargetPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SENDCOMM, "FLPACKET_SERVER_SENDCOMM", &CServerSendCommPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_USE_ITEM, "FLPACKET_SERVER_USE_ITEM", &CServerUseItemPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SCANNOTIFY, "FLPACKET_SERVER_SCANNOTIFY", &CServerScanNotifyPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_PLAYERLIST, "FLPACKET_SERVER_PLAYERLIST", &CServerPlayerListPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE, "FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE",
        &CServerRemoteObjectCargoUpdatePacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_MISCOBJUPDATE, "FLPACKET_SERVER_MISCOBJUPDATE",
        &CServerMiscObjUpdatePacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_FORMATION_UPDATE, "FLPACKET_SERVER_FORMATION_UPDATE",
        &CServerFormationUpdatePacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_OBJECTCARGOUPDATE, "FLPACKET_SERVER_OBJECTCARGOUPDATE",
        &CServerObjectCargoUpdatePacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SENDNNMESSAGE, "FLPACKET_SERVER_SENDNNMESSAGE",
        &CServerSendNNMessagePacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_SET_MUSIC, "FLPACKET_SERVER_SET_MUSIC", &CServerSetMusicPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_CANCEL_MUSIC, "FLPACKET_SERVER_CANCEL_MUSIC", &CServerCancelMusicPacket::Factory);
    packetFactory->RegisterType(FLPACKET_SERVER_PLAY_SOUND_EFFECT, "FLPACKET_SERVER_PLAY_SOUND_EFFECT",
        &CServerPlaySoundEffectPacket::Factory);
    return 0;
}
