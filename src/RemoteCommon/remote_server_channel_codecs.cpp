// The wire codecs of the server packet types, with the shared helpers they use (the
// 127-scale quantizer, float copies). Compiled into both RemoteClient.dll and RemoteServer.dll.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "remote_server_channel_codecs.h"
#include "common_goods.h" // EquipDesc, EquipDescVector, StringAlloc (0x24/0x25)
#include "common_text.h"
#include "common_net.h" // IsMPServer (0x29 Encode)
#include "server_createinfo.h" // CEqObjCreateInfo (fill / read)
#include <cstdlib>
#include <cwchar>
#include <map>
#include <new>
#include <string>

// ===== shared SERVER helpers =====
// The 127-scale quantizer and its inverse (e.g. CREATEGUIDED 0x37, RC 06b5c4bf / RS 06bef98f).
// The two doubles are RC 06b6c1e0 / 06b6c1e8, RS 06c0df40 / 06c0df48.
static const double RPC_SERVER_SCALE_127 = 127.0;
static const double RPC_SERVER_INVERSE_127 = 1.0 / 127.0;

unsigned char RPCServerQuantize127(const float* value) {
    unsigned short oldControl;
    unsigned short truncateControl;
    __int64 quantized;
    __asm {
        mov ecx, value
        fld dword ptr [ecx]
        fmul qword ptr RPC_SERVER_SCALE_127
        fnstcw oldControl
        mov ax, oldControl
        or ax, 0c00h
        mov truncateControl, ax
        fldcw truncateControl
        fistp qword ptr quantized
        fldcw oldControl
    }
    return static_cast<unsigned char>(quantized);
}

void RPCServerExpand127(unsigned char encoded, float* value) {
    const int quantized = static_cast<signed char>(encoded);
    __asm {
        mov ecx, value
        fild dword ptr quantized
        fmul qword ptr RPC_SERVER_INVERSE_127
        fstp dword ptr [ecx]
    }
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
    unsigned short oldControl;
    unsigned short truncateControl;
    __int64 quantized;
    __asm {
        mov ecx, value
        fld dword ptr [ecx]
        fmul qword ptr RPC_SERVER_SCALE_255
        fnstcw oldControl
        mov ax, oldControl
        or ax, 0c00h
        mov truncateControl, ax
        fldcw truncateControl
        fistp qword ptr quantized
        fldcw oldControl
    }
    return static_cast<unsigned char>(quantized);
}

// The byte ZERO-extended, times double 1/255, stored as float (06c09446, 06c09724).
static void RPCServerExpand255(unsigned char encoded, float* value) {
    const int widened = static_cast<int>(encoded);
    __asm {
        mov ecx, value
        fild dword ptr widened
        fmul qword ptr RPC_SERVER_INVERSE_255
        fstp dword ptr [ecx]
    }
}

// 06c089bc, the hull byte: the int hit points are rounded to a float before the divide by
// GetArchMaxHitPts, then * 255.0, _ftol, low byte. A zero maximum divides to an infinity whose
// _ftol result (0x8000000000000000) has a low byte of 0, as in retail.
static unsigned char RPCServerQuantizeHull(int hitPts, unsigned int archetypeID) {
    float points;
    __asm {
        fild dword ptr hitPts
        fstp dword ptr points
    }
    const int maxHitPts = Archetype::GetArchMaxHitPts(archetypeID);
    unsigned short oldControl;
    unsigned short truncateControl;
    __int64 quantized;
    __asm {
        fild dword ptr maxHitPts
        fdivr dword ptr points
        fmul qword ptr RPC_SERVER_SCALE_255
        fnstcw oldControl
        mov ax, oldControl
        or ax, 0c00h
        mov truncateControl, ax
        fldcw truncateControl
        fistp qword ptr quantized
        fldcw oldControl
    }
    return static_cast<unsigned char>(quantized);
}

// 06c0928a, the inverse: max * (zero-extended byte * 1/255), _ftol; the low dword is stored.
static int RPCServerExpandHull(unsigned char encoded, unsigned int archetypeID) {
    const int maxHitPts = Archetype::GetArchMaxHitPts(archetypeID);
    const int widened = static_cast<int>(encoded);
    unsigned short oldControl;
    unsigned short truncateControl;
    __int64 result;
    __asm {
        fild dword ptr maxHitPts
        fild dword ptr widened
        fmul qword ptr RPC_SERVER_INVERSE_255
        fmulp st(1), st
        fnstcw oldControl
        mov ax, oldControl
        or ax, 0c00h
        mov truncateControl, ax
        fldcw truncateControl
        fistp qword ptr result
        fldcw oldControl
    }
    return static_cast<int>(result);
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
    return g_RPCServerHardpointNames[code - 1u];
}

CRPCServerCreateObjectFields::CRPCServerCreateObjectFields()
    : m_ObjID(0), m_ArchetypeID(0), m_DockingBaseID(0), m_VibeGroupID(0), m_VoiceID(0), m_HitPts(0),
      m_LoadoutID(0) {
    m_Position.x = 0.0f;
    m_Position.y = 0.0f;
    m_Position.z = 0.0f;
    m_Orientation.w = 1.0f;
    m_Orientation.x = 0.0f;
    m_Orientation.y = 0.0f;
    m_Orientation.z = 0.0f;
}

// 06c08ac0, one record; the node's record is used untested.
static bool RPCServerEncodeCreateObjectEquip(CRPCWireStream& stream,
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
        code = static_cast<unsigned char>(RPCServerHardpointNameToCode(record->hardpoint));
        if (code == 0) flags |= EQUIP_RECORD_HARDPOINT_TEXT;
    }
    if (record->count == 1) flags |= EQUIP_RECORD_UNIT_COUNT;
    // float vs double 1.0 (06c0bab0): only an ordered equal sets the bit.
    if (static_cast<double>(record->health) == 1.0) flags |= EQUIP_RECORD_FULL_HEALTH;
    if (!stream.Put(&flags, 1u)) return false;
    if ((flags & EQUIP_RECORD_UNIT_COUNT) == 0) {
        if ((flags & EQUIP_RECORD_WIDE_COUNT) != 0) {
            if (!stream.Put(&record->count, 4u)) return false;
        } else {
            const unsigned char narrow = static_cast<unsigned char>(
                static_cast<unsigned int>(record->count) & 0xffu);
            if (!stream.Put(&narrow, 1u)) return false;
        }
    }
    if ((flags & EQUIP_RECORD_FULL_HEALTH) == 0) {
        const unsigned char health = RPCServerQuantize255(&record->health);   // before the check
        if (!stream.Put(&health, 1u)) return false;
    }
    const unsigned short smallArch = Archetype::LargeIDToSmallID(record->archID);
    if (!stream.Put(&smallArch, 2u)) return false;
    if ((flags & EQUIP_RECORD_WIDE_ID) != 0) {
        if (!stream.Put(&record->id, 2u)) return false;
    } else {
        const unsigned char narrow = static_cast<unsigned char>(record->id & 0xffu);
        if (!stream.Put(&narrow, 1u)) return false;
    }
    if ((flags & EQUIP_RECORD_NO_HARDPOINT) != 0) return true;
    if ((flags & EQUIP_RECORD_HARDPOINT_TEXT) != 0) {
        // Retail sends the LOW BYTE of the size, then copies the whole word's worth.
        const unsigned char length = static_cast<unsigned char>(record->hardpointSize & 0xffu);
        if (!stream.Put(&length, 1u)) return false;
        return stream.PutBlock(record->hardpoint, record->hardpointSize);
    }
    return stream.Put(&code, 1u);
}

// RC 06b50e50 / RS 06c08640.
unsigned int RPCServerCreateObjectEncode(CDAPacket& packet, CRPCWireStream& stream,
    const CRPCServerCreateObjectFields& fields) {
    (void)packet;
    if (!stream.Put(&fields.m_ObjID, 4u)) return PACKET_ENCODE_OVERFLOW;
    // The archetype is narrowed before its two bytes are checked.
    const unsigned short smallArch = Archetype::LargeIDToSmallID(fields.m_ArchetypeID);
    if (!stream.Put(&smallArch, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&fields.m_DockingBaseID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&fields.m_VibeGroupID, 4u)) return PACKET_ENCODE_OVERFLOW;
    // +0x34 goes out before +0x30; +0x38 / +0x3c never travel.
    if (!stream.Put(&fields.m_Costume.m_Body, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&fields.m_Costume.m_Head, 4u)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char idCount = static_cast<unsigned char>(
        static_cast<unsigned int>(fields.m_Costume.m_Count) & 0xffu);
    if (!stream.Put(&idCount, 1u)) return PACKET_ENCODE_OVERFLOW;
    // m_Count dwords as one m_Count << 2 byte block.
    if (!stream.PutBlock(fields.m_Costume.m_IDs,
            static_cast<unsigned int>(fields.m_Costume.m_Count) << 2))
        return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&fields.m_VoiceID, 4u)) return PACKET_ENCODE_OVERFLOW;
    // One 12-byte check, then an integer copy.
    if (!stream.Put(&fields.m_Position, 12u)) return PACKET_ENCODE_OVERFLOW;
    // All four bytes are computed first, x, y, z, w (memory order is w first), and only then
    // checked and written one by one.
    const unsigned char quatX = RPCServerQuantize127(&fields.m_Orientation.x);
    const unsigned char quatY = RPCServerQuantize127(&fields.m_Orientation.y);
    const unsigned char quatZ = RPCServerQuantize127(&fields.m_Orientation.z);
    const unsigned char quatW = RPCServerQuantize127(&fields.m_Orientation.w);
    if (!stream.Put(&quatX, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&quatY, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&quatZ, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&quatW, 1u)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char hull = RPCServerQuantizeHull(fields.m_HitPts, fields.m_ArchetypeID);
    if (!stream.Put(&hull, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (SinglePlayer()) {
        if (!stream.Put(&fields.m_LoadoutID, 4u)) return PACKET_ENCODE_OVERFLOW;
    }
    // A null equipment list ships a zero word.
    const std::list<RPCServerEquipRecord*>* records = fields.m_Equipment.m_Records;
    if (records == nullptr) {
        const unsigned short none = 0;
        if (!stream.Put(&none, 2u)) return PACKET_ENCODE_OVERFLOW;
    } else {
        const unsigned short count = static_cast<unsigned short>(records->size() & 0xffffu);
        if (!stream.Put(&count, 2u)) return PACKET_ENCODE_OVERFLOW;
        for (std::list<RPCServerEquipRecord*>::const_iterator it = records->begin();
             it != records->end(); ++it) {
            if (!RPCServerEncodeCreateObjectEquip(stream, *it)) return PACKET_ENCODE_OVERFLOW;
        }
    }
    // Collision groups: low byte of the count, then per node the Id's low byte and a 255-scale
    // health byte.
    const unsigned char groupCount =
        static_cast<unsigned char>(fields.m_CollisionGroups.size() & 0xffu);
    if (!stream.Put(&groupCount, 1u)) return PACKET_ENCODE_OVERFLOW;
    for (std::list<CollisionGroupDesc>::const_iterator group = fields.m_CollisionGroups.begin();
         group != fields.m_CollisionGroups.end(); ++group) {
        const unsigned char groupID = static_cast<unsigned char>(group->Id & 0xffu);
        if (!stream.Put(&groupID, 1u)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char health = RPCServerQuantize255(&group->Health);
        if (!stream.Put(&health, 1u)) return PACKET_ENCODE_OVERFLOW;
    }
    if (!SinglePlayer()) return 0;
    // The damage list only travels in single player; HitPts goes through x87.
    const unsigned int damageCount = static_cast<unsigned int>(fields.m_Damage.Entries.size());
    if (!stream.Put(&damageCount, 4u)) return PACKET_ENCODE_OVERFLOW;
    for (std::list<DamageEntry>::const_iterator entry = fields.m_Damage.Entries.begin();
         entry != fields.m_Damage.Entries.end(); ++entry) {
        if (!stream.Put(&entry->SubObjId, 2u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&entry->Fate, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutFloat(entry->HitPts)) return PACKET_ENCODE_OVERFLOW;
    }
    return 0;
}

// 06c09341, one record into the zeroed 0x18 block. Returns 0, the stream error, or (RC) 5
// when the hardpoint text allocation fails.
static unsigned int RPCServerDecodeCreateObjectEquip(CDAPacket& packet,
    CRPCWireStream& stream, RPCServerEquipRecord* record) {
    unsigned char flags = 0;
    if (!stream.Get(&flags, 1u)) return packet.m_MarshalError;
    record->mission = static_cast<unsigned char>((flags >> 1) & 1u);
    record->equipped = static_cast<unsigned char>(flags & 1u);
    if ((flags & EQUIP_RECORD_UNIT_COUNT) != 0) {
        record->count = 1;
    } else if ((flags & EQUIP_RECORD_WIDE_COUNT) != 0) {
        if (!stream.Get(&record->count, 4u)) return packet.m_MarshalError;
    } else {
        unsigned char narrow = 0;
        if (!stream.Get(&narrow, 1u)) return packet.m_MarshalError;
        record->count = static_cast<int>(narrow);
    }
    if ((flags & EQUIP_RECORD_FULL_HEALTH) != 0) {
        record->health = 1.0f;
    } else {
        unsigned char health = 0;
        if (!stream.Get(&health, 1u)) return packet.m_MarshalError;
        RPCServerExpand255(health, &record->health);
    }
    unsigned short smallArch = 0;
    if (!stream.Get(&smallArch, 2u)) return packet.m_MarshalError;
    record->archID = Archetype::SmallIDToLargeID(smallArch);
    if ((flags & EQUIP_RECORD_WIDE_ID) != 0) {
        if (!stream.Get(&record->id, 2u)) return packet.m_MarshalError;
    } else {
        unsigned char narrow = 0;
        if (!stream.Get(&narrow, 1u)) return packet.m_MarshalError;
        record->id = static_cast<unsigned short>(narrow);
    }
    if ((flags & EQUIP_RECORD_NO_HARDPOINT) != 0) {
        record->hardpointSize = 0;
        record->hardpoint = nullptr;
        return 0;
    }
    if ((flags & EQUIP_RECORD_HARDPOINT_TEXT) != 0) {
        unsigned char length = 0;
        if (!stream.Get(&length, 1u)) return packet.m_MarshalError;
        record->hardpointSize = static_cast<unsigned short>(length);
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
    if (!stream.Get(&code, 1u)) return packet.m_MarshalError;
    // An unknown code leaves the record without a hardpoint.
    const char* name = RPCServerHardpointCodeToName(static_cast<unsigned int>(code));
    if (name == nullptr) return 0;
    // strlen + 1 as a word, a bare operator new of that word.
    record->hardpointSize = static_cast<unsigned short>(std::strlen(name) + 1u);
    record->hardpoint = static_cast<char*>(
        ::operator new(static_cast<unsigned int>(record->hardpointSize), std::nothrow));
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
unsigned int RPCServerCreateObjectDecode(CDAPacket& packet, CRPCWireStream& stream,
    CRPCServerCreateObjectFields& fields) {
    if (!stream.Get(&fields.m_ObjID, 4u)) return packet.m_MarshalError;
    unsigned short smallArch = 0;
    if (!stream.Get(&smallArch, 2u)) return packet.m_MarshalError;
    fields.m_ArchetypeID = Archetype::SmallIDToLargeID(smallArch);
    if (!stream.Get(&fields.m_DockingBaseID, 4u)) return packet.m_MarshalError;
    if (!stream.Get(&fields.m_VibeGroupID, 4u)) return packet.m_MarshalError;
    if (!stream.Get(&fields.m_Costume.m_Body, 4u)) return packet.m_MarshalError;
    if (!stream.Get(&fields.m_Costume.m_Head, 4u)) return packet.m_MarshalError;
    fields.m_Costume.m_LeftHand = 0;
    fields.m_Costume.m_RightHand = 0;
    unsigned char idCount = 0;
    if (!stream.Get(&idCount, 1u)) return packet.m_MarshalError;
    // The RS reader copies m_Count ids into CEqObjCreateInfo::CostumeAccessory[8] with no bound
    // (RS 06bd52f1..06bd5302). The port fails a count above the eight slots; the sticky error
    // stops the caller's next field.
    if (idCount > RPC_COSTUME_ACCESSORY_SLOTS) {
        packet.m_MarshalError = PACKET_DECODE_OVERRUN;
        return packet.m_MarshalError;
    }
    fields.m_Costume.m_Count = static_cast<int>(idCount);
    if (fields.m_Costume.m_Count != 0) {
        const unsigned int bytes = static_cast<unsigned int>(fields.m_Costume.m_Count) << 2;
        // RC 06b518bd: the run is checked first (not committed); a failed allocation returns 5.
        // RS allocates before the check in retail and has no null test. The port tests the room
        // before allocating.
        if (!RPCWireFits(packet, bytes)) packet.m_MarshalError = PACKET_DECODE_OVERRUN;
        if (packet.m_MarshalError != 0) return packet.m_MarshalError;
        fields.m_Costume.m_IDs = static_cast<unsigned int*>(::operator new(bytes, std::nothrow));
        if (fields.m_Costume.m_IDs == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(fields.m_Costume.m_IDs, bytes)) return packet.m_MarshalError;
    }
    if (!stream.Get(&fields.m_VoiceID, 4u)) return packet.m_MarshalError;
    // One 12-byte check, then an integer copy (06bda4c0).
    if (!stream.Get(&fields.m_Position, 12u)) return packet.m_MarshalError;
    // The four bytes are read first, then sign-extended and stored x, y, z, w.
    unsigned char quatX = 0;
    unsigned char quatY = 0;
    unsigned char quatZ = 0;
    unsigned char quatW = 0;
    if (!stream.Get(&quatX, 1u)) return packet.m_MarshalError;
    if (!stream.Get(&quatY, 1u)) return packet.m_MarshalError;
    if (!stream.Get(&quatZ, 1u)) return packet.m_MarshalError;
    if (!stream.Get(&quatW, 1u)) return packet.m_MarshalError;
    RPCServerExpand127(quatX, &fields.m_Orientation.x);
    RPCServerExpand127(quatY, &fields.m_Orientation.y);
    RPCServerExpand127(quatZ, &fields.m_Orientation.z);
    RPCServerExpand127(quatW, &fields.m_Orientation.w);
    unsigned char hull = 0;
    if (!stream.Get(&hull, 1u)) return packet.m_MarshalError;
    fields.m_HitPts = RPCServerExpandHull(hull, fields.m_ArchetypeID);
    if (SinglePlayer()) {
        if (!stream.Get(&fields.m_LoadoutID, 4u)) return packet.m_MarshalError;
    }
    unsigned short equipCount = 0;
    if (!stream.Get(&equipCount, 2u)) return packet.m_MarshalError;
    // The counter lives in the stack slot the collision loop below copies from.
    unsigned int equipIndex = 0;
    for (; static_cast<unsigned short>(equipIndex) < equipCount; ++equipIndex) {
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
        fields.m_Equipment.PushBack(record);
        const unsigned int error = RPCServerDecodeCreateObjectEquip(packet, stream, record);
        if (error != 0) return error;
    }
    unsigned char groupCount = 0;
    if (!stream.Get(&groupCount, 1u)) return packet.m_MarshalError;
    for (unsigned int group = 0; group < static_cast<unsigned int>(groupCount); ++group) {
        // The node is linked first; its value is the stack pair {equipment counter, residue}
        // (06bd59e0). The Id word is overwritten below and the counter's high word is 0; the
        // residue is overwritten by the health read or the packet fails, so 0 here is exact.
        CollisionGroupDesc value;
        value.Id = static_cast<unsigned short>(equipIndex & 0xffffu);
        value.Pad02 = static_cast<unsigned short>(equipIndex >> 16);
        value.Health = 0.0f;
        fields.m_CollisionGroups.push_back(value);
        CollisionGroupDesc& linked = fields.m_CollisionGroups.back();
        unsigned char groupID = 0;
        if (!stream.Get(&groupID, 1u)) return packet.m_MarshalError;
        linked.Id = static_cast<unsigned short>(groupID);
        unsigned char health = 0;
        if (!stream.Get(&health, 1u)) return packet.m_MarshalError;
        RPCServerExpand255(health, &linked.Health);
    }
    if (!SinglePlayer()) return 0;
    unsigned int damageCount = 0;
    if (!stream.Get(&damageCount, 4u)) return packet.m_MarshalError;
    for (unsigned int index = 0; index < damageCount; ++index) {
        // The seeded entry is linked and counted before the reads fill it in place.
        DamageEntry value;
        value.SubObjId = SUBOBJ_ID_NONE;
        value.HitPts = -1.0f;
        value.Fate = DamageEntry::SubObjFate::None;
        fields.m_Damage.Entries.push_back(value);
        ++fields.m_Damage.Count;
        DamageEntry& linked = fields.m_Damage.Entries.back();
        if (!stream.Get(&linked.SubObjId, 2u)) return packet.m_MarshalError;
        if (!stream.Get(&linked.Fate, 4u)) return packet.m_MarshalError;
        if (!stream.Get(&linked.HitPts, 4u)) return packet.m_MarshalError;     // integer move
    }
    return 0;
}

// RC 06b382f0 (__cdecl). Every store is an integer move except the equipment records' health
// (x87 inside the record builder).
void RPCServerCreateObjectFill(const CEqObjCreateInfo* info,
    CRPCServerCreateObjectFields* fields) {
    fields->m_ObjID = info->ObjId;
    fields->m_ArchetypeID = info->ArchetypeNickname;
    fields->m_DockingBaseID = info->DockingBaseId;
    fields->m_VibeGroupID = info->VibeGroupId;
    fields->m_VoiceID = info->VoiceId;
    fields->m_HitPts = info->HitPts;
    fields->m_LoadoutID = info->LoadoutId;
    fields->m_Costume.m_Head = info->CostumeHead;
    fields->m_Costume.m_Body = info->CostumeBody;
    fields->m_Costume.m_LeftHand = info->CostumeLeftHand;
    fields->m_Costume.m_RightHand = info->CostumeRightHand;
    fields->m_Costume.m_Count = info->CostumeAccessoryCount;
    // A bare operator new of CostumeAccessoryCount << 2, stored untested; the copy (signed, count >
    // 0) is not bounded by the eight slots: reproduced on purpose.
    fields->m_Costume.m_IDs = static_cast<unsigned int*>(::operator new(
        static_cast<unsigned int>(info->CostumeAccessoryCount) << 2, std::nothrow));
    const unsigned int* accessories = &info->CostumeAccessory[0];
    for (int index = 0; index < info->CostumeAccessoryCount; ++index) {
        fields->m_Costume.m_IDs[index] = accessories[index];
    }
    std::memcpy(&fields->m_Position, &info->Position, 12u);
    std::memcpy(&fields->m_Orientation, &info->Orientation, 16u);
    // The record builder RC 06b38210 inlined with all = true.
    RPCServerEquipHandleFromVector(&info->Equipment, &fields->m_Equipment, true);
    fields->m_CollisionGroups = info->CollisionGroups;
    fields->m_Damage = info->Damage;
}

// Common's VC6 vector<EquipDesc>::insert(end, 1, value) as RS 06bd5398 calls it:
// without room, a block of size + max(size, 1) elements, the old elements and the
// new one copy-constructed into it, the old block freed; otherwise one copy at end.
static void RPCServerEquipDescVectorInsertEnd(EquipDescVector* vector, const EquipDesc& value) {
    if (static_cast<unsigned int>(vector->Cap - vector->End) < 1u) {
        const unsigned int size = (vector->Begin == nullptr)
            ? 0u : static_cast<unsigned int>(vector->End - vector->Begin);
        const unsigned int capacity = size + ((1u < size) ? size : 1u);
        EquipDesc* block = static_cast<EquipDesc*>(
            ::operator new(sizeof(EquipDesc) * capacity, std::nothrow));
        EquipDesc* out = block;
        for (EquipDesc* in = vector->Begin; in != vector->End; ++in, ++out) {
            new (out) EquipDesc(*in);
        }
        new (out) EquipDesc(value);
        ::operator delete(vector->Begin);
        vector->Cap = block + capacity;
        vector->End = block + size + 1u;
        vector->Begin = block;
        return;
    }
    new (vector->End) EquipDesc(value);
    ++vector->End;
}

// RS 06bd52a0 (__cdecl).
void RPCServerCreateObjectRead(const CRPCServerCreateObjectFields* fields,
    CEqObjCreateInfo* info) {
    info->ObjId = fields->m_ObjID;
    info->ArchetypeNickname = fields->m_ArchetypeID;
    info->DockingBaseId = fields->m_DockingBaseID;
    info->CostumeBody = fields->m_Costume.m_Body;
    info->CostumeHead = fields->m_Costume.m_Head;
    info->CostumeRightHand = fields->m_Costume.m_RightHand;
    info->CostumeLeftHand = fields->m_Costume.m_LeftHand;
    info->CostumeAccessoryCount = fields->m_Costume.m_Count;
    // A signed count > 0, then an unsigned loop that re-reads the packet's count; not bounded
    // by the eight slots; the decoder admits at most eight.
    if (fields->m_Costume.m_Count > 0) {
        unsigned int* accessories = &info->CostumeAccessory[0];
        for (unsigned int index = 0; index < static_cast<unsigned int>(fields->m_Costume.m_Count);
             ++index) {
            accessories[index] = fields->m_Costume.m_IDs[index];
        }
    }
    info->VibeGroupId = fields->m_VibeGroupID;
    info->VoiceId = fields->m_VoiceID;
    info->HitPts = fields->m_HitPts;
    info->LoadoutId = fields->m_LoadoutID;
    // The position moves through x87 (load z, y, x; store x, y, z).
    const float* positionIn = &fields->m_Position.x;
    float* positionOut = &info->Position.x;
    __asm {
        mov eax, positionIn
        mov edx, positionOut
        fld dword ptr [eax + 8]
        fld dword ptr [eax + 4]
        fld dword ptr [eax]
        fstp dword ptr [edx]
        fstp dword ptr [edx + 4]
        fstp dword ptr [edx + 8]
    }
    // An identity quaternion is built in place, then overwritten with integer moves.
    info->Orientation.w = 1.0f;
    info->Orientation.z = 0.0f;
    info->Orientation.y = 0.0f;
    info->Orientation.x = 0.0f;
    std::memcpy(&info->Orientation, &fields->m_Orientation, 16u);
    // Per record (used untested) a default EquipDesc is appended and filled through Common's
    // setters in this order.
    const std::list<RPCServerEquipRecord*>* records = fields->m_Equipment.m_Records;
    if (records != nullptr) {
        for (std::list<RPCServerEquipRecord*>::const_iterator it = records->begin();
             it != records->end(); ++it) {
            const RPCServerEquipRecord* record = *it;
            const EquipDesc blank;
            RPCServerEquipDescVectorInsertEnd(&info->Equipment, blank);
            EquipDesc* slot = info->Equipment.End - 1;
            slot->set_arch_id(record->archID);
            slot->set_count(record->count);
            slot->set_id(record->id);
            slot->set_equipped(record->equipped);                           // raw byte
            slot->set_status(record->health);
            if (record->hardpointSize > 0) {
                CacheString hardpoint;
                hardpoint.Value = StringAlloc(record->hardpoint, false);
                slot->set_hardpoint(hardpoint);
            } else {
                slot->make_internal();
            }
        }
    }
    info->CollisionGroups = fields->m_CollisionGroups;
    info->Damage = fields->m_Damage;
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

// ===== SERVER 0x01..0x1f =====
// Bodies compiled into both DLLs: each RC/RS pair below differs only in addresses.

// RC 06b3e780 / RS 06bdb450 (= rpclocal 06d90480). The count is the low word of the list's
// size. Retail loads all three entry fields before writing (the error exit pops the unused
// float); PutFloat loads after the check instead, with the same bytes and error paths.
unsigned int CDAPDamageSpaceObj::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Damage.bDestroyed, 1u)) return PACKET_ENCODE_OVERFLOW;             // raw byte
    if (!stream.Put(&m_Damage.Cause, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Damage.InflictorId, 4u)) return PACKET_ENCODE_OVERFLOW;
    const unsigned short count = static_cast<unsigned short>(m_Damage.Entries.size());
    if (!stream.Put(&count, 2u)) return PACKET_ENCODE_OVERFLOW;
    for (std::list<DamageEntry>::const_iterator it = m_Damage.Entries.begin();
         it != m_Damage.Entries.end(); ++it) {
        if (!stream.Put(&it->SubObjId, 2u)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char fate = static_cast<unsigned char>(
            static_cast<unsigned int>(it->Fate) & 0xffu);
        if (!stream.Put(&fate, 1u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutFloat(it->HitPts)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b3e9c0 / RS 06bdb690 (= rpclocal 06d906c0). The decoder APPENDS to the list the ctor
// built; the count is only the (unsigned) loop bound. Each entry is read into a temporary (Fate
// byte zero-extended, float through x87) and only then linked in. The byte at +0x30 is stored
// raw, reproduced on purpose.
unsigned int CDAPDamageSpaceObj::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Damage.bDestroyed, 1u)) return m_MarshalError;
    if (!stream.Get(&m_Damage.Cause, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Damage.InflictorId, 4u)) return m_MarshalError;
    unsigned short count = 0;
    if (!stream.Get(&count, 2u)) return m_MarshalError;
    for (unsigned int index = 0; index < static_cast<unsigned int>(count); ++index) {
        // Retail seeds the temporary with SUBOBJ_ID_NONE, -1.0f, 0; every field is overwritten
        // below.
        DamageEntry entry;
        if (!stream.Get(&entry.SubObjId, 2u)) return m_MarshalError;
        unsigned char fate = 0;
        if (!stream.Get(&fate, 1u)) return m_MarshalError;
        if (!stream.Reserve(4u, PACKET_DECODE_OVERRUN)) return m_MarshalError;
        RPCServerX87CopyFloat(&entry.HitPts,
            reinterpret_cast<const float*>(m_MarshalPtr));
        stream.CommitReadPointer(4u);
        entry.Fate = static_cast<DamageEntry::SubObjFate>(static_cast<unsigned int>(fate));
        m_Damage.Entries.push_back(entry);
        ++m_Damage.Count;
    }
    return stream.Finish(outLength, false);
}

// RC 06b5cf10 / RS 06bf03e0.
unsigned int CServerDestroyObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_DestroyType, 1u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5d030 / RS 06bf0500.
unsigned int CServerDestroyObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_DestroyType, 1u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// RC 06b4b2e0 / RS 06be5e00.
CServerLaunchPacket::CServerLaunchPacket() : CDAPacket(FLPACKET_SERVER_LAUNCH) {
    m_Position.x = 0.0f;
    m_Position.y = 0.0f;
    m_Position.z = 0.0f;
    m_Orientation.w = 1.0f;
    m_Orientation.x = 0.0f;
    m_Orientation.y = 0.0f;
    m_Orientation.z = 0.0f;
}

// RC 06b5e770 / RS 06bf2fc0. m_Position and m_Orientation are each one reservation followed by
// an integer dword copy (06b3a160 / 06b39ec0).
unsigned int CServerLaunchPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ShipID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_LaunchObjID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_LaunchPosIndex, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Position, 12u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Orientation, 16u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5e970 / RS 06bf31c0.
unsigned int CServerLaunchPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ShipID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_LaunchObjID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_LaunchPosIndex, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Position, 12u)) return m_MarshalError;
    if (!stream.Get(&m_Orientation, 16u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// RC 06b5eb10 / RS 06bf3360: prints m_Position only.
void CServerLaunchPacket::Dump(std::ostream& out) const {
    out << "   X: " << m_Position.x << "\n";
    out << "   Y: " << m_Position.y << "\n";
    out << "   Z: " << m_Position.z << "\n";
}

// RC 06b5fed0 / RS 06bf4aa0. The double crosses the x87 stack after its 8-byte reservation;
// signaling NaNs are quieted as in retail. The destination is cached before the store and the
// pointer committed after it.
unsigned int CServerCharSelectVerifiedPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_RepInstance, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Reserve(8u, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    const double* source = &m_Time;
    const unsigned int cached = m_MarshalPtr;
    double* destination = reinterpret_cast<double*>(cached);
    __asm {
        mov eax, source
        mov edx, destination
        fld qword ptr [eax]
        fstp qword ptr [edx]
    }
    m_MarshalPtr = cached + 8u;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5fff0 / RS 06bf4bc0: the double is read back as two integer dwords.
unsigned int CServerCharSelectVerifiedPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_RepInstance, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Time, 8u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// RC 06b60100 / RS 06bf4cd0.
void CServerCharSelectVerifiedPacket::Dump(std::ostream& out) const {
    out << "   RepInstance: " << m_RepInstance << " time: " << m_Time << "\n";
}

// RC 06b5cc60 / RS 06bf0130.
unsigned int CServerActivateObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Activate, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ActivateParam, 4u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5cdb0 / RS 06bf0280.
unsigned int CServerActivateObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Activate, 1u)) return m_MarshalError;
    if (!stream.Get(&m_ActivateParam, 4u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// Blob family 1a/1d/1e/1f encode, RC 06b3d170/06b3d9f0/06b3e240/06b3d4d0 and RS
// 06bf68a0/06bf6bc0/06bf7390/06bf76b0. size 0 still runs every check.
unsigned int RPCServerBlobEncode(CDAPacket& packet, const unsigned int& size,
    const unsigned char* data, unsigned char** bufferHolder, unsigned int capacity,
    unsigned int* outLength) {
    CRPCWireStream stream(packet, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&size, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(data, size)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Blob family decode, RC 06b3d2b0/06b3db30/06b3e380/06b3d610: read size; check cursor+size
// against the limit WITHOUT committing it (0x17); operator new(size), null -> return 5; then
// commit/check the body again and copy it. The RS copies (06bf69e0/06bf6d00/06bf74d0/06bf77f0)
// allocate with no prior check and no null test. A block already held is overwritten, not
// freed (native).
unsigned int RPCServerBlobDecode(CDAPacket& packet, unsigned int& size,
    unsigned char*& data, const unsigned char* buffer, unsigned int inSize,
    unsigned int* outLength) {
    CRPCWireStream stream(packet, const_cast<unsigned char*>(buffer), inSize);
    if (!stream.Get(&size, 4u)) return packet.m_MarshalError;
    if (!RPCWireFits(packet, size)) packet.m_MarshalError = PACKET_DECODE_OVERRUN;
    if (packet.m_MarshalError != 0) return packet.m_MarshalError;
    data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
    if (data == nullptr) return PACKET_NO_MEMORY;
    if (!stream.Get(data, size)) return packet.m_MarshalError;
    return stream.Finish(outLength, false);
}

// 0x04 CREATESHIP. RS addresses; the RC bodies are identical except the decoder's null test.

// RS 06be5340 (the block's members are built by CRPCServerCreateObjectFields).
CServerCreateShipPacket::CServerCreateShipPacket()
    : CDAPacket(FLPACKET_SERVER_CREATESHIP), m_UsingTradelane(0), m_Throttle(0.0f), m_OwnerPlayer(0),
      m_GroupNameID(0), m_ReputationRank(0), m_GroupID(0), m_NameASize(0), m_NameA(nullptr),
      m_NameBSize(0), m_NameB(nullptr), m_DisplayNameLength(0), m_DisplayName(nullptr),
      m_Affiliation(0), m_Attitude(0.0f), m_MarkedBy(0) {
    m_Velocity.x = 0.0f;
    m_Velocity.y = 0.0f;
    m_Velocity.z = 0.0f;
    m_AngularVelocity.x = 0.0f;
    m_AngularVelocity.y = 0.0f;
    m_AngularVelocity.z = 0.0f;
}

// RS 06bf0c10.
CServerCreateShipPacket::~CServerCreateShipPacket() {
    if (m_DisplayName != nullptr) {
        ::operator delete(m_DisplayName);
        m_DisplayName = nullptr;
    }
    if (m_NameB != nullptr) ::operator delete(m_NameB);
    if (m_NameA != nullptr) ::operator delete(m_NameA);
}

// RS 06bf0da0 / RC 06b3f9b0.
unsigned int CServerCreateShipPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    // The return is discarded; the sticky error stops the next field.
    RPCServerCreateObjectEncode(*this, stream, m_Object);
    unsigned char flags = 0;
    if (m_UsingTradelane != 0) flags = CREATE_SHIP_FLAG_USING_TRADELANE;
    if (m_OwnerPlayer != 0) flags |= CREATE_SHIP_FLAG_OWNER_PLAYER;                                        // dword test
    if (m_MarkedBy != 0) flags |= CREATE_SHIP_FLAG_MARKED_BY;
    if (!stream.Put(&flags, 1u)) return PACKET_ENCODE_OVERFLOW;
    // One 12-byte check, then an integer copy (06bda4c0).
    if (!stream.Put(&m_Velocity, 12u)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char throttleByte = RPCServerQuantize127(&m_Throttle);
    if (!stream.Put(&throttleByte, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_GroupNameID, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ReputationRank, 1u)) return PACKET_ENCODE_OVERFLOW;
    if ((flags & CREATE_SHIP_FLAG_OWNER_PLAYER) != 0) {
        const unsigned char owner = static_cast<unsigned char>(m_OwnerPlayer & 0xffu);
        if (!stream.Put(&owner, 1u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_GroupID, 2u)) return PACKET_ENCODE_OVERFLOW;
        if (!SinglePlayer()) {
            // The low byte of the length, then 2 * length bytes.
            const unsigned char length =
                static_cast<unsigned char>(static_cast<unsigned int>(m_DisplayNameLength) & 0xffu);
            if (!stream.Put(&length, 1u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.PutBlock(m_DisplayName,
                    static_cast<unsigned int>(m_DisplayNameLength) << 1))
                return PACKET_ENCODE_OVERFLOW;
        }
    } else if (!SinglePlayer()) {
        if (!stream.Put(&m_NameASize, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(m_NameA, m_NameASize)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_NameBSize, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(m_NameB, m_NameBSize)) return PACKET_ENCODE_OVERFLOW;
    }
    if (!SinglePlayer()) {
        if (!stream.Put(&m_Affiliation, 4u)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char attitudeByte = RPCServerQuantize127(&m_Attitude);
        if (!stream.Put(&attitudeByte, 1u)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RS 06bf12d0 / RC 06b3fee0. Returns the stream error, or 5 when the display name allocation
// fails (the RS copy has no null test).
unsigned int CServerCreateShipPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // The return is discarded; the sticky error stops the next field.
    RPCServerCreateObjectDecode(*this, stream, m_Object);
    unsigned char flags = 0;
    if (!stream.Get(&flags, 1u)) return m_MarshalError;
    // The bits only ever SET the bytes.
    if ((flags & CREATE_SHIP_FLAG_USING_TRADELANE) != 0) m_UsingTradelane = 1;
    if ((flags & CREATE_SHIP_FLAG_MARKED_BY) != 0) m_MarkedBy = 1;
    // One 12-byte check, then an integer copy (06bda4c0).
    if (!stream.Get(&m_Velocity, 12u)) return m_MarshalError;
    unsigned char throttleByte = 0;
    if (!stream.Get(&throttleByte, 1u)) return m_MarshalError;
    RPCServerExpand127(throttleByte, &m_Throttle);
    if (!stream.Get(&m_GroupNameID, 2u)) return m_MarshalError;
    if (!stream.Get(&m_ReputationRank, 1u)) return m_MarshalError;
    if ((flags & CREATE_SHIP_FLAG_OWNER_PLAYER) != 0) {
        unsigned char owner = 0;
        if (!stream.Get(&owner, 1u)) return m_MarshalError;
        m_OwnerPlayer = static_cast<unsigned int>(owner);
        if (!stream.Get(&m_GroupID, 2u)) return m_MarshalError;
        if (!SinglePlayer()) {
            unsigned char length = 0;
            if (!stream.Get(&length, 1u)) return m_MarshalError;
            // Sign-extended (06bf14e1): a length byte of 0x80 or more is negative.
            m_DisplayNameLength = static_cast<int>(static_cast<signed char>(length));
            const unsigned int bytes = static_cast<unsigned int>(m_DisplayNameLength) << 1;
            // RC 06b400fb: the run is checked first (not committed); a failed allocation
            // returns 5. RS allocates before the check in retail. The port tests the room
            // before allocating (a length byte of 0x80 or more gives a size of 0xFFFFFF00 or
            // more and fails).
            if (!RPCWireFits(*this, bytes)) m_MarshalError = PACKET_DECODE_OVERRUN;
            if (m_MarshalError != 0) return m_MarshalError;
            m_DisplayName = static_cast<wchar_t*>(::operator new(bytes + 2u, std::nothrow));
            if (m_DisplayName == nullptr) return PACKET_NO_MEMORY;
            if (!stream.Get(m_DisplayName, bytes)) return m_MarshalError;
            m_DisplayName[m_DisplayNameLength] = L'\0';
        }
    } else if (!SinglePlayer()) {
        // RS 06bec240 / RC 06b4eb30: both returns discarded.
        RPCWireDecodeOwnedBlock(*this, stream, m_NameASize, m_NameA);
        RPCWireDecodeOwnedBlock(*this, stream, m_NameBSize, m_NameB);
    }
    if (!SinglePlayer()) {
        if (!stream.Get(&m_Affiliation, 4u)) return m_MarshalError;
        unsigned char attitudeByte = 0;
        if (!stream.Get(&attitudeByte, 1u)) return m_MarshalError;
        RPCServerExpand127(attitudeByte, &m_Attitude);
    }
    return stream.Finish(outLength, false);
}

// ===== end SERVER 0x01..0x1f =====

// ===== SERVER 0x20..0x3f =====
// Bodies compiled into both DLLs; each RC/RS pair named below differs only in addresses.

// --- equipment list (0x24 SETEQUIPMENT, 0x25 SETCARGO) ---

// RC 06b3a450 / RS 06bdc790: every record's hardpoint, then the record, then the
// list (nodes, dummy node, header). The handle pointer itself is left as it is.
CRPCServerEquipHandle::~CRPCServerEquipHandle() {
    if (m_Records == nullptr) return;
    for (std::list<RPCServerEquipRecord*>::iterator it = m_Records->begin();
        it != m_Records->end(); ++it) {
        RPCServerEquipRecord* record = *it;
        if (record != nullptr) {
            if (record->hardpoint != nullptr) ::operator delete(record->hardpoint);
            ::operator delete(record);
        }
    }
    delete m_Records;
}

// RC 06b3a820: the list is created on the first push_back; when that allocation fails the
// record is dropped.
void CRPCServerEquipHandle::PushBack(RPCServerEquipRecord* record) {
    if (m_Records == nullptr) {
        m_Records = new (std::nothrow) std::list<RPCServerEquipRecord*>();
        if (m_Records == nullptr) return;
    }
    m_Records->push_back(record);
}

// RC 06b3a510 / RS 06bdc850. A record whose allocation fails is skipped. Fields are integer
// copies (health included); the hardpoint is re-allocated with the record's size and copied up
// to its terminator, not by size.
void CRPCServerEquipHandle::AppendCopy(const CRPCServerEquipHandle& source) {
    if (source.m_Records == nullptr) return;
    if (m_Records == nullptr) {
        m_Records = new (std::nothrow) std::list<RPCServerEquipRecord*>();
        if (m_Records == nullptr) return;
    }
    for (std::list<RPCServerEquipRecord*>::const_iterator it = source.m_Records->begin();
        it != source.m_Records->end(); ++it) {
        const RPCServerEquipRecord* from = *it;
        RPCServerEquipRecord* record = static_cast<RPCServerEquipRecord*>(
            ::operator new(sizeof(RPCServerEquipRecord), std::nothrow));
        if (record == nullptr) continue;
        record->hardpoint = nullptr;
        record->hardpointSize = from->hardpointSize;
        record->archID = from->archID;
        std::memcpy(&record->health, &from->health, 4u);
        record->count = from->count;
        record->id = from->id;
        record->equipped = from->equipped;
        record->mission = from->mission;
        if (record->hardpointSize > 0) {
            record->hardpoint = static_cast<char*>(
                ::operator new(record->hardpointSize, std::nothrow));
            const char* text = from->hardpoint;
            char* out = record->hardpoint;
            char value;
            do {
                value = *text++;
                *out++ = value;
            } while (value != '\0');
        }
        m_Records->push_back(record);
    }
}

// RC 06b38210. End is read once; a record allocation is not checked, so a failure writes
// through null, reproduced on purpose. Health moves through x87. The hardpoint size is
// strlen + 1 truncated to 16 bits for both the stored size and the allocation, while the copy
// runs to the terminator.
void RPCServerEquipHandleFromVector(const EquipDescVector* source,
    CRPCServerEquipHandle* handle, bool all) {
    const EquipDesc* end = source->End;
    for (const EquipDesc* desc = source->Begin; desc != end; ++desc) {
        if (!all && desc->bEquipped != 0) continue;
        RPCServerEquipRecord* record = static_cast<RPCServerEquipRecord*>(
            ::operator new(sizeof(RPCServerEquipRecord), std::nothrow));
        // Retail's inlined record constructor zeroes every field (RC 06b38210); the copies below
        // overwrite all but mission and, for internal equipment, hardpointSize and hardpoint.
        if (record != nullptr) {
            record->archID = 0;
            record->count = 0;
            std::memset(&record->health, 0, 4u);
            record->id = 0;
            record->equipped = 0;
            record->mission = 0;
            record->hardpointSize = 0;
            record->hardpoint = nullptr;
        }
        record->archID = desc->ArchId;
        record->count = desc->Count;
        RPCServerX87CopyFloat(&record->health, &desc->Health);
        record->id = desc->Id;
        record->equipped = desc->bEquipped;
        if (!desc->is_internal()) {
            const unsigned int length = static_cast<unsigned int>(std::strlen(desc->Hardpoint)) + 1u;
            record->hardpointSize = static_cast<unsigned short>(length);
            record->hardpoint = static_cast<char*>(
                ::operator new(static_cast<unsigned short>(length), std::nothrow));
            const char* text = desc->Hardpoint;
            char* out = record->hardpoint;
            char value;
            do {
                value = *text++;
                *out++ = value;
            } while (value != '\0');
        }
        handle->PushBack(record);
    }
}

// RS 06bd5130. Reserve(list size) first (Common's vector<EquipDesc> reserve inlined), then one
// default EquipDesc per non-null record, filled through Common's setters in retail order.
// Every caller passes a fresh vector, so the native insert never grows it here.
void RPCServerEquipVectorFromHandle(const CRPCServerEquipHandle* handle,
    EquipDescVector* dest) {
    const std::list<RPCServerEquipRecord*>* list = handle->m_Records;
    if (list == nullptr) return;
    const unsigned int wanted = static_cast<unsigned int>(list->size());
    const unsigned int capacity = (dest->Begin == nullptr)
        ? 0u : static_cast<unsigned int>(dest->Cap - dest->Begin);
    if (capacity < wanted) {
        EquipDesc* block = static_cast<EquipDesc*>(::operator new(sizeof(EquipDesc) * wanted));
        EquipDesc* out = block;
        for (EquipDesc* in = dest->Begin; in != dest->End; ++in, ++out) {
            new (out) EquipDesc(*in);
        }
        const unsigned int oldSize = static_cast<unsigned int>(dest->End - dest->Begin);
        ::operator delete(dest->Begin);
        dest->Cap = block + wanted;
        dest->End = block + oldSize;
        dest->Begin = block;
    }
    for (std::list<RPCServerEquipRecord*>::const_iterator it = list->begin();
        it != list->end(); ++it) {
        const RPCServerEquipRecord* record = *it;
        if (record == nullptr) continue;
        EquipDesc* slot = new (dest->End) EquipDesc();
        ++dest->End;
        slot->set_arch_id(record->archID);
        slot->set_count(record->count);
        slot->set_status(record->health);
        slot->set_id(record->id);
        slot->set_equipped(record->equipped);
        if (record->hardpointSize > 0) {
            CacheString hardpoint;
            hardpoint.Value = StringAlloc(record->hardpoint, false);
            slot->set_hardpoint(hardpoint);
        } else {
            slot->make_internal();
        }
    }
}

// RC 06b4f860 (shared by 0x24/0x25 through vtable 06b6e0f4): the handle's contents,
// then the 4-byte handle itself.
CServerEquipListPacketBase::~CServerEquipListPacketBase() {
    delete m_Equipment;
}

// RC 06b3c510 / 06b3c770 (identical bodies). A failed handle allocation leaves the
// packet without one.
void CServerEquipListPacketBase::AssignEquipment(const CRPCServerEquipHandle& source) {
    if (m_Equipment == nullptr) {
        m_Equipment = new (std::nothrow) CRPCServerEquipHandle();
    }
    if (m_Equipment != nullptr) {
        m_Equipment->AppendCopy(source);
    }
}

// RS 06bdc770 / 06bdce60 (identical bodies).
void CServerEquipListPacketBase::ExtractEquipment(CRPCServerEquipHandle* dest) const {
    if (m_Equipment != nullptr) {
        dest->AppendCopy(*m_Equipment);
    }
}

// RC 06b3c370 / 06b3c5d0, RS 06bdc590 / 06bdcc80.
unsigned int CServerEquipListPacketBase::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // A nonzero helper result is returned unchanged without touching m_MarshalError.
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned int result = EncodeEquipment(stream);
    if (result != 0) return result;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b3c440 / 06b3c6a0, RS 06bdc660 / 06bdcd50.
unsigned int CServerEquipListPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    const unsigned int result = DecodeEquipment(stream);
    if (result != 0) return result;
    return stream.Finish(outLength, false);
}

// RC 06b4f8d0 / RS 06becfb0. Wire: u16 count (list size truncated), then per record in list
// order: count, health (x87), archID, u16 id, byte equipped, byte mission, u16
// hardpointSize, hardpointSize raw bytes. The walk covers the whole list, not the truncated
// count. A failed reservation returns 0x16 without rewriting the sticky m_MarshalError.
unsigned int CServerEquipListPacketBase::EncodeEquipment(CRPCWireStream& stream) {
    const std::list<RPCServerEquipRecord*>* countList =
        (m_Equipment != nullptr) ? m_Equipment->m_Records : nullptr;
    const unsigned short count =
        (countList != nullptr) ? static_cast<unsigned short>(countList->size()) : static_cast<unsigned short>(0);
    if (!stream.Put(&count, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (count == 0) return 0;
    // The list is fetched again after the count write; a null holder ends the encode
    // successfully.
    const std::list<RPCServerEquipRecord*>* list =
        (m_Equipment != nullptr) ? m_Equipment->m_Records : nullptr;
    if (list == nullptr) return 0;
    for (std::list<RPCServerEquipRecord*>::const_iterator it = list->begin();
        it != list->end(); ++it) {
        const RPCServerEquipRecord* record = *it;
        if (!stream.Put(&record->count, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutFloat(record->health)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->archID, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->id, 2u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->equipped, 1u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->mission, 1u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->hardpointSize, 2u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(record->hardpoint, record->hardpointSize)) return PACKET_ENCODE_OVERFLOW;
    }
    return 0;
}

// RC 06b4fb10 / RS 06bed1f0. The decoded records are appended to whatever handle the packet
// already has. A record whose allocation fails is skipped; retail links a record only after its
// last field and leaks it when a field fails; the port links it first, so the packet frees it.
// Hardpoint body: RC bounds-checks it before the cursor moves and returns 5 on a failed
// allocation; RS allocates first in retail, with no prior check and no null test; the port
// follows RC.
unsigned int CServerEquipListPacketBase::DecodeEquipment(CRPCWireStream& stream) {
    unsigned short count;
    if (!stream.Get(&count, 2u)) return m_MarshalError;
    if (count == 0) return 0;
    if (m_Equipment == nullptr) {
        m_Equipment = new (std::nothrow) CRPCServerEquipHandle();
    }
    for (unsigned short index = 0; index < count; ++index) {
        RPCServerEquipRecord* record = static_cast<RPCServerEquipRecord*>(
            ::operator new(sizeof(RPCServerEquipRecord), std::nothrow));
        if (record == nullptr) continue;
        record->archID = 0;
        record->count = 0;
        std::memset(&record->health, 0, 4u);
        record->id = 0;
        record->equipped = 0;
        record->mission = 0;
        record->hardpointSize = 0;
        record->hardpoint = nullptr;
        // Retail links the record after its last field and leaks it when one fails; the port
        // links it first, so the packet frees it.
        m_Equipment->PushBack(record);
        if (!stream.Get(&record->count, 4u)) return m_MarshalError;
        if (!stream.Get(&record->health, 4u)) return m_MarshalError;
        if (!stream.Get(&record->archID, 4u)) return m_MarshalError;
        if (!stream.Get(&record->id, 2u)) return m_MarshalError;
        if (!stream.Get(&record->equipped, 1u)) return m_MarshalError;
        if (!stream.Get(&record->mission, 1u)) return m_MarshalError;
        if (!stream.Get(&record->hardpointSize, 2u)) return m_MarshalError;
        // Retail takes any 16-bit size; the receivers intern the name for the life of the
        // process. The port fails a hardpoint block above RPC_HARDPOINT_MAX_SIZE.
        if (record->hardpointSize > RPC_HARDPOINT_MAX_SIZE) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        if (!RPCWireFits(*this, record->hardpointSize)) m_MarshalError = PACKET_DECODE_OVERRUN;
        if (m_MarshalError != 0) return m_MarshalError;
        record->hardpoint = static_cast<char*>(::operator new(record->hardpointSize, std::nothrow));
        if (record->hardpoint == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(record->hardpoint, record->hardpointSize)) return m_MarshalError;
        // Retail (RC 06b4fd4f / RS 06bed1f0) keeps a hardpoint without a terminator, which
        // CRPCServerEquipHandle::AppendCopy then copies to the first zero byte past both blocks
        // and StringAlloc runs strlen on; the port refuses it with the decoder's overrun error.
        if (record->hardpointSize != 0 && record->hardpoint[record->hardpointSize - 1] != '\0') {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
    }
    return 0;
}

// --- 0x27 REQUESTCREATESHIPRESP: RC 06b5ba90 / 06b5bbb0, RS 06beef60 / 06bef080 ---
unsigned int CServerRequestCreateShipRespPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_Success, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ShipID, 4u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CServerRequestCreateShipRespPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_Success, 1u)) return m_MarshalError;
    if (!stream.Get(&m_ShipID, 4u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x2a ADJUSTATTITUDE: RC 06b5e230 / 06b5e350, RS 06bf21b0 / 06bf22d0 ---
// The float goes through x87 on encode and an integer move on decode.
unsigned int CServerAdjustAttitudePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_VibeHandle, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_Attitude)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CServerAdjustAttitudePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_VibeHandle, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Attitude, 4u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x2d CREATECOUNTER ---
static_assert(sizeof(CServerCreateCounterPacket) == 0x68, "CREATECOUNTER is operator new(0x68)");

// RC 06b4aab0 / RS 06be55d0.
CServerCreateCounterPacket::CServerCreateCounterPacket() : CDAPacket(FLPACKET_SERVER_CREATECOUNTER) {
    m_ArchetypeNickname = 0;
    m_ObjID = 0;
    m_OwnerPlayer = 0;
    m_OwnerID = 0;
    m_SubObjID = SUBOBJ_ID_NONE;
    m_Orientation.w = 1.0f;
    m_Orientation.x = 0.0f;
    m_Orientation.y = 0.0f;
    m_Orientation.z = 0.0f;
    m_Position.x = 0.0f;
    m_Position.y = 0.0f;
    m_Position.z = 0.0f;
    m_Velocity.x = 0.0f;
    m_Velocity.y = 0.0f;
    m_Velocity.z = 0.0f;
    m_AngularVelocity.x = 0.0f;
    m_AngularVelocity.y = 0.0f;
    m_AngularVelocity.z = 0.0f;
}

// RC 06b5dcc0 / RS 06bf1c40. The quaternion and the three vectors are integer copies
// (06b39ec0 / 06b3a160).
unsigned int CServerCreateCounterPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ArchetypeNickname, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ObjID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_OwnerPlayer, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_OwnerID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SubObjID, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Orientation, 16u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Position, 12u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Velocity, 12u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_AngularVelocity, 12u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5dfb0 / RS 06bf1f30.
unsigned int CServerCreateCounterPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ArchetypeNickname, 4u)) return m_MarshalError;
    if (!stream.Get(&m_ObjID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_OwnerPlayer, 4u)) return m_MarshalError;
    if (!stream.Get(&m_OwnerID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_SubObjID, 2u)) return m_MarshalError;
    if (!stream.Get(&m_Orientation, 16u)) return m_MarshalError;
    if (!stream.Get(&m_Position, 12u)) return m_MarshalError;
    if (!stream.Get(&m_Velocity, 12u)) return m_MarshalError;
    if (!stream.Get(&m_AngularVelocity, 12u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x37 CREATEGUIDED ---
static_assert(sizeof(CServerCreateGuidedPacket) == 0x58, "CREATEGUIDED is operator new(0x58)");

// RC 06b4a460 / RS 06be4f60: only m_Position and m_Orientation are written.
CServerCreateGuidedPacket::CServerCreateGuidedPacket() : CDAPacket(FLPACKET_SERVER_CREATEGUIDED) {
    m_Position.x = 0.0f;
    m_Position.y = 0.0f;
    m_Position.z = 0.0f;
    m_Orientation.w = 1.0f;
    m_Orientation.x = 0.0f;
    m_Orientation.y = 0.0f;
    m_Orientation.z = 0.0f;
}

// RC 06b5c310 / RS 06bef7e0. The small id is computed before its reservation; all four
// orientation bytes are quantized, x, y, z, w, after the m_Position commit and before the first of
// their one-byte reservations.
unsigned int CServerCreateGuidedPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned short smallID = Archetype::LargeIDToSmallID(m_ArchetypeNickname);
    if (!stream.Put(&smallID, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_OwnerID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SubObjID, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TargetID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TargetSubObjID, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ObjID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Position, 12u)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char x = RPCServerQuantize127(&m_Orientation.x);
    const unsigned char y = RPCServerQuantize127(&m_Orientation.y);
    const unsigned char z = RPCServerQuantize127(&m_Orientation.z);
    const unsigned char w = RPCServerQuantize127(&m_Orientation.w);
    if (!stream.Put(&x, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&y, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&z, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&w, 1u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5c640 / RS 06befb10. m_OwnerPlayer is zeroed before the first read (it is not sent).
// The four bytes are all read before any is expanded into x, y, z, w.
unsigned int CServerCreateGuidedPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    m_OwnerPlayer = 0;
    unsigned short smallID;
    if (!stream.Get(&smallID, 2u)) return m_MarshalError;
    m_ArchetypeNickname = Archetype::SmallIDToLargeID(smallID);
    if (!stream.Get(&m_OwnerID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_SubObjID, 2u)) return m_MarshalError;
    if (!stream.Get(&m_TargetID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_TargetSubObjID, 2u)) return m_MarshalError;
    if (!stream.Get(&m_ObjID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Position, 12u)) return m_MarshalError;
    unsigned char x;
    unsigned char y;
    unsigned char z;
    unsigned char w;
    if (!stream.Get(&x, 1u)) return m_MarshalError;
    if (!stream.Get(&y, 1u)) return m_MarshalError;
    if (!stream.Get(&z, 1u)) return m_MarshalError;
    if (!stream.Get(&w, 1u)) return m_MarshalError;
    RPCServerExpand127(x, &m_Orientation.x);
    RPCServerExpand127(y, &m_Orientation.y);
    RPCServerExpand127(z, &m_Orientation.z);
    RPCServerExpand127(w, &m_Orientation.w);
    return stream.Finish(outLength, false);
}

// --- 0x22 SYSTEM_SWITCH_IN ---
static_assert(sizeof(CServerSystemSwitchInPacket) == 0x44, "SYSTEM_SWITCH_IN is operator new(0x44)");

// RC 06b4a790 / RS 06be5290.
CServerSystemSwitchInPacket::CServerSystemSwitchInPacket() : CDAPacket(FLPACKET_SERVER_SYSTEM_SWITCH_IN) {
    m_Position.x = 0.0f;
    m_Position.y = 0.0f;
    m_Position.z = 0.0f;
    m_Orientation.w = 1.0f;
    m_Orientation.x = 0.0f;
    m_Orientation.y = 0.0f;
    m_Orientation.z = 0.0f;
}

// RC 06b5d3d0 / RS 06bf08a0. Vector/quaternion are integer copies (06b3a160 / 06b39ec0).
unsigned int CServerSystemSwitchInPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ShipID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_JumpObjTypeBits, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Position, 12u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Orientation, 16u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5d5a0 / RS 06bf0a70.
unsigned int CServerSystemSwitchInPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ShipID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_JumpObjTypeBits, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Position, 12u)) return m_MarshalError;
    if (!stream.Get(&m_Orientation, 16u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x31 EXPLODEASTEROIDMINE ---
static_assert(sizeof(CServerExplodeAsteroidMinePacket) == 0x30,
    "EXPLODEASTEROIDMINE is operator new(0x30)");

// RC 06b4ab90 / RS 06be56b0: +0x20..+0x2c = 0 as dwords.
CServerExplodeAsteroidMinePacket::CServerExplodeAsteroidMinePacket()
    : CDAPacket(FLPACKET_SERVER_EXPLODEASTEROIDMINE) {
    m_MineID = 0;
    std::memset(&m_Position, 0, sizeof(m_Position));
}

// RC 06b42c90 / RS 06bdb9a0: m_Position is an integer copy (06b3a160).
unsigned int CServerExplodeAsteroidMinePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_MineID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Position, 12u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b42de0 / RS 06bdbaf0.
unsigned int CServerExplodeAsteroidMinePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_MineID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Position, 12u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x38 ITEMTRACTORED ---
static_assert(sizeof(CServerItemTractoredPacket) == 0x2c, "ITEMTRACTORED is operator new(0x2c)");

// RC 06b4a510 / RS 06be5010.
CServerItemTractoredPacket::CServerItemTractoredPacket() : CDAPacket(FLPACKET_SERVER_ITEMTRACTORED) {
    m_LootID = 0;
    m_ShipID = 0;
    m_TractorEquipID = 0;
    m_UnitsTaken = 0;
}

// RC 06b5c980 / RS 06befe50.
unsigned int CServerItemTractoredPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_LootID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ShipID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TractorEquipID, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_UnitsTaken, 2u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5cb00 / RS 06beffd0.
unsigned int CServerItemTractoredPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_LootID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_ShipID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_TractorEquipID, 2u)) return m_MarshalError;
    if (!stream.Get(&m_UnitsTaken, 2u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x2e SETADDITEM ---
static_assert(sizeof(CServerSetAddItemPacket) == 0x40, "SETADDITEM is operator new(0x40)");

// RC 06b49e60 / RS 06be4920.
CServerSetAddItemPacket::CServerSetAddItemPacket() : CDAPacket(FLPACKET_SERVER_SETADDITEM) {
    m_HardpointSize = 0;
    m_Mission = 0;
    m_Hardpoint = nullptr;
}

// RC 06b3c800 / RS 06bee710.
CServerSetAddItemPacket::~CServerSetAddItemPacket() {
    if (m_Hardpoint != nullptr) ::operator delete(m_Hardpoint);
}

// RC 06b3cd50.
void CServerSetAddItemPacket::SetHardpoint(const char* source, unsigned int length) {
    if (length == 0 || source == nullptr) return;
    const unsigned int size = length + 1u;
    m_Hardpoint = static_cast<char*>(::operator new(size, std::nothrow));
    std::memcpy(m_Hardpoint, source, size);
    m_HardpointSize = size;
}

// RC 06b3c850 / RS 06bee740. m_Health goes through x87.
unsigned int CServerSetAddItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ArchID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Count, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_Health)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Equipped, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Mission, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_AddResult, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_HardpointSize, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (m_HardpointSize != 0) {
        if (!stream.PutBlock(m_Hardpoint, m_HardpointSize)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b3cad0 / RS 06bee9c0. m_Health is an integer move here. The hardpoint block: RC checks
// cursor + size WITHOUT committing (0x17) and returns 5 on a failed allocation; RS allocates
// with no prior check and no null test in retail.
unsigned int CServerSetAddItemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ArchID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_ID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Count, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Health, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Equipped, 1u)) return m_MarshalError;
    if (!stream.Get(&m_Mission, 1u)) return m_MarshalError;
    if (!stream.Get(&m_AddResult, 4u)) return m_MarshalError;
    if (!stream.Get(&m_HardpointSize, 4u)) return m_MarshalError;
    if (m_HardpointSize != 0) {
        // Retail takes any 32-bit size (one block can fill StringAlloc's pool); the port fails a
        // hardpoint block above RPC_HARDPOINT_MAX_SIZE.
        if (m_HardpointSize > RPC_HARDPOINT_MAX_SIZE) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        // RS allocates with no prior check in retail; the port tests the room before allocating.
        if (!RPCWireFits(*this, m_HardpointSize)) m_MarshalError = PACKET_DECODE_OVERRUN;
        if (m_MarshalError != 0) return m_MarshalError;
        m_Hardpoint = static_cast<char*>(::operator new(m_HardpointSize, std::nothrow));
        if (m_Hardpoint == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(m_Hardpoint, m_HardpointSize)) return m_MarshalError;
        // StringAlloc (RemoteServer's receiver) runs strlen on the hardpoint; retail stores the
        // bytes without looking for a terminator. The port fails one whose last byte is not 0.
        if (m_Hardpoint[m_HardpointSize - 1] != '\0') {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
    }
    return stream.Finish(outLength, false);
}

// --- 0x32 REQUESTSPACESCRIPT ---
static_assert(sizeof(CServerRequestSpaceScriptPacket) == 0x3c,
    "REQUESTSPACESCRIPT is operator new(0x3c)");

// RC 06b4b990 / RS 06be64b0.
CServerRequestSpaceScriptPacket::CServerRequestSpaceScriptPacket()
    : CDAPacket(FLPACKET_SERVER_REQUESTSPACESCRIPT) {
    m_ObjectID = 0;
    m_Position[0] = 0;
    m_Position[1] = 0;
    m_Position[2] = 0;
    m_Mode = 1;
    m_Name = nullptr;
    // Retail leaves m_NameSize as the heap block held it, and SetName does not write it for an
    // empty name; Encode then sends that value and, when it is not 0, copies that many bytes
    // from the null m_Name. The port starts it at 0, the size of no name.
    m_NameSize = 0;
}

// RC 06b43ed0.
CServerRequestSpaceScriptPacket::~CServerRequestSpaceScriptPacket() {
    if (m_Name != nullptr) ::operator delete(m_Name);
}

// RC 06b44240.
void CServerRequestSpaceScriptPacket::SetName(const char* source, unsigned int length) {
    if (length == 0 || source == nullptr) return;
    if (m_Name != nullptr) ::operator delete(m_Name);
    const unsigned int size = length + 1u;
    m_Name = static_cast<char*>(::operator new(size, std::nothrow));
    std::memcpy(m_Name, source, size);
    m_NameSize = size;
}

// RC 06b43f20 / RS 06bf4780.
unsigned int CServerRequestSpaceScriptPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_NameSize, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (m_NameSize != 0) {
        if (!stream.PutBlock(m_Name, m_NameSize)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RS 06bf48f0 copies the name into m_Name with no allocation at all. RC 06b44090 checks the name
// block without committing (0x17), frees the old m_Name and allocates (null -> 5). The port
// skips the name and keeps m_Name null.
unsigned int CServerRequestSpaceScriptPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_NameSize, 4u)) return m_MarshalError;
    if (m_NameSize != 0) {
        // RS 06bf49af..06bf49bf copies the name to the packet's m_Name, which nothing allocated,
        // and faults. The port reads past the name's bytes when they lie inside the block and
        // leaves m_Name null: the request is handled as one without a name.
        if (!stream.Reserve(m_NameSize, PACKET_DECODE_OVERRUN)) return m_MarshalError;
        stream.CommitReadPointer(m_NameSize);
    }
    return stream.Finish(outLength, false);
}

// --- 0x33 SETMISSIONOBJECTIVESTATE ---
static_assert(sizeof(CServerSetMissionObjectiveStatePacket) == 0x2c,
    "SETMISSIONOBJECTIVESTATE is operator new(0x2c)");

// RC 06b5ebc0 / RS 06bf3410.
unsigned int CServerSetMissionObjectiveStatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_MissionID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ObjectiveIndex, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_State, 2u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5ed10 / RS 06bf3560.
unsigned int CServerSetMissionObjectiveStatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_MissionID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_ObjectiveIndex, 4u)) return m_MarshalError;
    if (!stream.Get(&m_State, 2u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x34 REPLACEMISSIONOBJECTIVE ---
static_assert(sizeof(CServerReplaceMissionObjectivePacket) == 0x30,
    "REPLACEMISSIONOBJECTIVE is operator new(0x30)");

// RC 06b4b5c0 / RS 06be60e0.
CServerReplaceMissionObjectivePacket::~CServerReplaceMissionObjectivePacket() {
    if (m_TextData != nullptr) ::operator delete(m_TextData);
}

// RC 06b5f320 / RS 06bf3b70: the block goes out even when m_TextSize is 0.
unsigned int CServerReplaceMissionObjectivePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_MissionID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ObjectiveIndex, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TextSize, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_TextData, m_TextSize)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5f4a0 / RS 06bf3cf0: the block helper's status is discarded and 0 is stored over
// m_MarshalError (RS 06bf3d9a), so an overrunning block decodes as success. The port returns
// the helper's failure.
unsigned int CServerReplaceMissionObjectivePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_MissionID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_ObjectiveIndex, 4u)) return m_MarshalError;
    const unsigned int result = RPCWireDecodeOwnedBlock(*this, stream, m_TextSize, m_TextData);
    if (result != 0) return result;
    return stream.Finish(outLength, false);
}

// --- 0x35 SETMISSIONOBJECTIVES ---

// RC 06b4b8c0 / RS 06be63e0.
CServerSetMissionObjectivesPacket::CServerSetMissionObjectivesPacket()
    : CDAPacket(FLPACKET_SERVER_SETMISSIONOBJECTIVES) {
    m_Count = 0;
}

// RC 06b44d20 / RS 06bdaad0: the records here; m_TextB and m_TextA free themselves.
CServerSetMissionObjectivesPacket::~CServerSetMissionObjectivesPacket() {
    for (std::list<RPCServerMissionObjectiveRecord*>::iterator it = m_Objectives.begin();
         it != m_Objectives.end(); ++it) {
        RPCServerMissionObjectiveRecord* record = *it;
        if (record != nullptr) {
            if (record->data != nullptr) ::operator delete(record->data);
            ::operator delete(record);
        }
    }
    m_Objectives.clear();
}

// RC 06b44e20.
void CServerSetMissionObjectivesPacket::PushObjective(RPCServerMissionObjectiveRecord* record) {
    if (record == nullptr) return;
    m_Objectives.push_back(record);
    ++m_Count;
}

// RS 06bdac30.
RPCServerMissionObjectiveRecord* CServerSetMissionObjectivesPacket::ObjectiveAt(
    unsigned int index) const {
    unsigned int at = 0;
    for (std::list<RPCServerMissionObjectiveRecord*>::const_iterator it = m_Objectives.begin();
         it != m_Objectives.end(); ++it, ++at) {
        if (at == index) return *it;
    }
    return nullptr;
}

// RC 06b44ea0 / RS 06bdac60. The records go out only when m_Count is non-zero; the loop
// then runs to the end of the list, not to m_Count, and reads each record without a
// null test.
unsigned int CServerSetMissionObjectivesPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_MissionID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Count, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_MissionType, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TextA.m_Size, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_TextA.m_Data, m_TextA.m_Size)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TextB.m_Size, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_TextB.m_Data, m_TextB.m_Size)) return PACKET_ENCODE_OVERFLOW;
    if (m_Count != 0) {
        for (std::list<RPCServerMissionObjectiveRecord*>::const_iterator it = m_Objectives.begin();
             it != m_Objectives.end(); ++it) {
            const RPCServerMissionObjectiveRecord* record = *it;
            if (!stream.Put(&record->state, 1u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->size, 4u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.PutBlock(record->data, record->size)) return PACKET_ENCODE_OVERFLOW;
        }
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b451e0 returns 0x17 when either text block helper fails; RS 06bdafa0 ignores both
// results and stores 0 over m_MarshalError at the end (06bdb141). The port returns the failure
// in both builds. A null record is written through; retail leaks a record whose block fails,
// the port links it first so the packet frees it. m_Count is not touched.
unsigned int CServerSetMissionObjectivesPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_MissionID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Count, 4u)) return m_MarshalError;
    if (!stream.Get(&m_MissionType, 4u)) return m_MarshalError;
    if (RPCWireDecodeOwnedBlock(*this, stream, m_TextA.m_Size, m_TextA.m_Data) != 0) return PACKET_DECODE_OVERRUN;
    if (RPCWireDecodeOwnedBlock(*this, stream, m_TextB.m_Size, m_TextB.m_Data) != 0) return PACKET_DECODE_OVERRUN;
    for (unsigned int index = 0; index < m_Count; ++index) {
        RPCServerMissionObjectiveRecord* record = static_cast<RPCServerMissionObjectiveRecord*>(
            ::operator new(sizeof(RPCServerMissionObjectiveRecord), std::nothrow));
        if (record != nullptr) {
            record->size = 0;
            record->data = nullptr;
        }
        m_Objectives.push_back(record);
        if (!stream.Get(&record->state, 1u)) return m_MarshalError;
        if (RPCWireDecodeOwnedBlock(*this, stream, record->size, record->data) != 0) return PACKET_DECODE_OVERRUN;
    }
    return stream.Finish(outLength, false);
}

// --- 0x3c REPAIROBJECT ---
static_assert(sizeof(CServerRepairObjectPacket) == 0x2c, "REPAIROBJECT is operator new(0x2c)");

// RC 06b4c4d0 / RS 06be70d0.
CServerRepairObjectPacket::CServerRepairObjectPacket() : CDAPacket(FLPACKET_SERVER_REPAIROBJECT) {
    m_ObjectID = 0;
    m_EquipID = 0;
    m_Points = 0;
}

// RC 06b61970 / RS 06bf7b50.
unsigned int CServerRepairObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_EquipID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Points, 4u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b61ac0 / RS 06bf7ca0.
unsigned int CServerRepairObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_EquipID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Points, 4u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// RC 06b61bf0 / RS 06bf7dd0: operator<<(unsigned) for the two ids, operator<<(int) for m_Points.
void CServerRepairObjectPacket::Dump(std::ostream& out) const {
    out << "   Object ID  : " << m_ObjectID << "\n";
    out << "   Equip ID   : " << m_EquipID << "\n";
    out << "   Points     : " << m_Points << "\n";
}

// --- 0x28 CREATELOOT ---

// RC 06b44b40 (list node 0x50 bytes).
void CServerCreateLootPacket::AddLoot(const RPCServerLootRecord& record) {
    m_Loot.push_back(record);
}

// RC 06b442a0 / RS 06bddfd0. The list size goes out as a byte; when that byte is zero no
// record is written, otherwise the walk covers the whole list. Each small id is computed
// before its reservation. velocity and orientation travel only in single player.
unsigned int CServerCreateLootPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_OwnerID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Kind, 1u)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char count = static_cast<unsigned char>(m_Loot.size());
    if (!stream.Put(&count, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (count != 0) {
        for (std::list<RPCServerLootRecord>::const_iterator it = m_Loot.begin();
            it != m_Loot.end(); ++it) {
            const RPCServerLootRecord& record = *it;
            if (!stream.Put(&record.lootID, 4u)) return PACKET_ENCODE_OVERFLOW;
            const unsigned short contentsID = Archetype::LargeIDToSmallID(record.contentsNickname);
            if (!stream.Put(&contentsID, 2u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.PutFloat(record.contentsHitPts)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.units, 2u)) return PACKET_ENCODE_OVERFLOW;
            const unsigned short containerID = Archetype::LargeIDToSmallID(record.containerNickname);
            if (!stream.Put(&containerID, 2u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.PutFloat(record.hitPts)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.nameOverride, 4u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.position, 12u)) return PACKET_ENCODE_OVERFLOW;
            if (SinglePlayer()) {
                if (!stream.Put(&record.velocity, 12u)) return PACKET_ENCODE_OVERFLOW;
                if (!stream.Put(&record.orientation, 16u)) return PACKET_ENCODE_OVERFLOW;
            }
            if (!stream.Put(&record.markedBy, 1u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.temporary, 1u)) return PACKET_ENCODE_OVERFLOW;
        }
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b44700 / RS 06bde430. Per record a zeroed record (06b44ba0) is appended first, then the
// fields are read straight into the node, so a field failure leaves it in the list. Floats are
// integer copies.
unsigned int CServerCreateLootPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_OwnerID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Kind, 1u)) return m_MarshalError;
    unsigned char count;
    if (!stream.Get(&count, 1u)) return m_MarshalError;
    for (unsigned char index = 0; index < count; ++index) {
        RPCServerLootRecord fresh;
        fresh.lootID = 0;
        fresh.contentsNickname = 0;
        std::memset(&fresh.contentsHitPts, 0, 4u);
        fresh.units = 0;
        fresh.Pad0e = 0;
        fresh.containerNickname = 0;
        std::memset(&fresh.hitPts, 0, 4u);
        fresh.nameOverride = 0;
        std::memset(&fresh.position, 0, sizeof(fresh.position));
        std::memset(&fresh.velocity, 0, sizeof(fresh.velocity));
        fresh.orientation.w = 1.0f;
        fresh.orientation.x = 0.0f;
        fresh.orientation.y = 0.0f;
        fresh.orientation.z = 0.0f;
        fresh.markedBy = 0;
        fresh.temporary = 0;
        fresh.Pad46[0] = 0;
        fresh.Pad46[1] = 0;
        m_Loot.push_back(fresh);
        RPCServerLootRecord& record = m_Loot.back();
        if (!stream.Get(&record.lootID, 4u)) return m_MarshalError;
        unsigned short contentsID;
        if (!stream.Get(&contentsID, 2u)) return m_MarshalError;
        record.contentsNickname = Archetype::SmallIDToLargeID(contentsID);
        if (!stream.Get(&record.contentsHitPts, 4u)) return m_MarshalError;
        if (!stream.Get(&record.units, 2u)) return m_MarshalError;
        unsigned short containerID;
        if (!stream.Get(&containerID, 2u)) return m_MarshalError;
        record.containerNickname = Archetype::SmallIDToLargeID(containerID);
        if (!stream.Get(&record.hitPts, 4u)) return m_MarshalError;
        if (!stream.Get(&record.nameOverride, 4u)) return m_MarshalError;
        if (!stream.Get(&record.position, 12u)) return m_MarshalError;
        if (SinglePlayer()) {
            if (!stream.Get(&record.velocity, 12u)) return m_MarshalError;
            if (!stream.Get(&record.orientation, 16u)) return m_MarshalError;
        }
        if (!stream.Get(&record.markedBy, 1u)) return m_MarshalError;
        if (!stream.Get(&record.temporary, 1u)) return m_MarshalError;
    }
    return stream.Finish(outLength, false);
}

// --- relation lists (0x29, 0x2b) ---

// RC 06b3f6c0 / 06b43da0, RS 06bddef0 / 06bdd430.
void RPCServerRelationListAppendCopy(std::list< ::Reputation::Relation*>& dest,
    const std::list< ::Reputation::Relation*>& source) {
    for (std::list< ::Reputation::Relation*>::const_iterator it = source.begin();
        it != source.end(); ++it) {
        const ::Reputation::Relation* from = *it;
        if (from == nullptr) continue;
        ::Reputation::Relation* copy = static_cast< ::Reputation::Relation*>(
            ::operator new(sizeof(::Reputation::Relation), std::nothrow));
        std::memcpy(&copy->Feeling, &from->Feeling, 4u);
        copy->GroupId = from->GroupId;
        dest.push_back(copy);
    }
}

// --- 0x29 SETREPUTATION ---

// RC 06b4af30 / RS 06be5a50.
CServerSetReputationPacket::CServerSetReputationPacket() : CDAPacket(FLPACKET_SERVER_SETREPUTATION) {
    m_Attitude = 0.0f;
    m_MaskAffiliation = SET_REPUTATION_MASK_AFFILIATION;
    m_MaskNames = SET_REPUTATION_MASK_NAMES;
    m_MaskDisplayName = SET_REPUTATION_MASK_DISPLAY_NAME;
    m_MaskRelationsByte = SET_REPUTATION_MASK_RELATIONS_BYTE;
    m_MaskRelationsWord = SET_REPUTATION_MASK_RELATIONS_WORD;
    m_Flags = 0;
    m_Target = 0;
    m_Affiliation = kNoAffiliation;
    m_DisplayNameLength = 0;
    m_DisplayName = nullptr;
}

// RC 06b3ed00 / RS 06bdd4e0; m_NameB and m_NameA free themselves.
CServerSetReputationPacket::~CServerSetReputationPacket() {
    for (std::list< ::Reputation::Relation*>::iterator it = m_Relations.begin();
        it != m_Relations.end(); ++it) {
        if (*it != nullptr) ::operator delete(*it);
    }
    if (m_DisplayName != nullptr) ::operator delete(m_DisplayName);
    m_Relations.clear();
}

// RC 06b3f670.
void CServerSetReputationPacket::SetDisplayName(const wchar_t* source, unsigned int length) {
    if (source == nullptr || length == 0) return;
    const unsigned int count = length + 1u;
    m_DisplayName = static_cast<wchar_t*>(::operator new(count * 4u, std::nothrow));
    std::memcpy(m_DisplayName, source, count * 2u);
    m_DisplayNameLength = static_cast<int>(count);
}

// RC 06b3ee10 / RS 06bdd5e0. m_Flags is rebuilt on every encode: m_Affiliation != -1 sets
// the low byte of m_MaskAffiliation; in single player a non-zero m_DisplayNameLength sets
// m_MaskDisplayName, a non-zero first dword of either flattened block sets m_MaskNames (both
// blocks are read without a null test, reproduced on purpose), and a non-zero list size
// sets m_MaskRelationsWord when it is above 0xff (signed compare), m_MaskRelationsByte
// otherwise. The relation count is the list size only in single player (0 otherwise).
// The presence tests use the low byte of each mask.
unsigned int CServerSetReputationPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    unsigned int relationCount = 0;
    m_Flags = 0;
    if (m_Affiliation != kNoAffiliation) {
        m_Flags = static_cast<unsigned char>(m_MaskAffiliation);
    }
    if (SinglePlayer()) {
        if (m_DisplayNameLength != 0) {
            m_Flags = static_cast<unsigned char>(m_Flags | static_cast<unsigned char>(m_MaskDisplayName));
        }
        unsigned int firstA;
        unsigned int firstB;
        std::memcpy(&firstA, m_NameA.m_Data, 4u);
        bool names = firstA != 0;
        if (!names) {
            std::memcpy(&firstB, m_NameB.m_Data, 4u);
            names = firstB != 0;
        }
        if (names) {
            m_Flags = static_cast<unsigned char>(m_Flags | static_cast<unsigned char>(m_MaskNames));
        }
        relationCount = static_cast<unsigned int>(m_Relations.size());
        if (relationCount != 0) {
            if (static_cast<int>(relationCount) > 0xff) {
                m_Flags = static_cast<unsigned char>(m_Flags | static_cast<unsigned char>(m_MaskRelationsWord));
            } else {
                m_Flags = static_cast<unsigned char>(m_Flags | static_cast<unsigned char>(m_MaskRelationsByte));
            }
        }
    }
    if (!stream.Put(&m_Flags, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Target, 4u)) return PACKET_ENCODE_OVERFLOW;
    if ((static_cast<unsigned char>(m_MaskAffiliation) & m_Flags) != 0) {
        if (!stream.Put(&m_Affiliation, 4u)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((static_cast<unsigned char>(m_MaskDisplayName) & m_Flags) != 0) {
        const unsigned char length = static_cast<unsigned char>(m_DisplayNameLength);
        if (!stream.Put(&length, 1u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(m_DisplayName, static_cast<unsigned int>(m_DisplayNameLength) << 1)) {
            return PACKET_ENCODE_OVERFLOW;
        }
    }
    if ((static_cast<unsigned char>(m_MaskNames) & m_Flags) != 0) {
        if (!stream.Put(&m_NameA.m_Size, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(m_NameA.m_Data, m_NameA.m_Size)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_NameB.m_Size, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(m_NameB.m_Data, m_NameB.m_Size)) return PACKET_ENCODE_OVERFLOW;
    }
    if (IsMPServer()) {
        if (!stream.PutFloat(m_Attitude)) return PACKET_ENCODE_OVERFLOW;
    } else if (relationCount != 0) {
        if ((static_cast<unsigned char>(m_MaskRelationsWord) & m_Flags) != 0) {
            const unsigned short count = static_cast<unsigned short>(relationCount);
            if (!stream.Put(&count, 2u)) return PACKET_ENCODE_OVERFLOW;
        } else {
            const unsigned char count = static_cast<unsigned char>(relationCount);
            if (!stream.Put(&count, 1u)) return PACKET_ENCODE_OVERFLOW;
        }
        for (std::list< ::Reputation::Relation*>::const_iterator it = m_Relations.begin();
            it != m_Relations.end(); ++it) {
            const ::Reputation::Relation* relation = *it;
            if (!stream.PutFloat(relation->Feeling)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&relation->GroupId, 4u)) return PACKET_ENCODE_OVERFLOW;
        }
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b3f290 / RS 06bdda60. m_Affiliation is -1 when its bit is clear. In single player: the
// display name (signed byte length; RC checks the room before allocating, the RS copy allocates
// first; neither tests the allocation), the two FmtStr blocks (results discarded), then the
// relations (allocations not null-tested). Otherwise m_Attitude as an integer copy. 0 is stored
// over m_MarshalError at the end, so a failed block still decodes as success. Reproduced on
// purpose.
unsigned int CServerSetReputationPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_Flags, 1u)) return m_MarshalError;
    if (!stream.Get(&m_Target, 4u)) return m_MarshalError;
    if ((static_cast<unsigned char>(m_MaskAffiliation) & m_Flags) != 0) {
        if (!stream.Get(&m_Affiliation, 4u)) return m_MarshalError;
    } else {
        m_Affiliation = kNoAffiliation;
    }
    if (SinglePlayer()) {
        if ((static_cast<unsigned char>(m_MaskDisplayName) & m_Flags) != 0) {
            signed char length;
            if (!stream.Get(&length, 1u)) return m_MarshalError;
            m_DisplayNameLength = static_cast<int>(length);
            if (m_MarshalCursor + (static_cast<unsigned int>(m_DisplayNameLength) << 1) > m_MarshalLimit) {
                m_MarshalError = PACKET_DECODE_OVERRUN;
            }
            if (m_MarshalError != 0) return m_MarshalError;
            m_DisplayName = static_cast<wchar_t*>(::operator new(
                static_cast<unsigned int>(m_DisplayNameLength) * 4u + 4u, std::nothrow));
            if (!stream.Get(m_DisplayName, static_cast<unsigned int>(m_DisplayNameLength) << 1)) {
                return m_MarshalError;
            }
            m_DisplayName[m_DisplayNameLength] = 0;
        } else {
            m_DisplayNameLength = 0;
        }
        if ((static_cast<unsigned char>(m_MaskNames) & m_Flags) != 0) {
            RPCWireDecodeOwnedBlock(*this, stream, m_NameA.m_Size, m_NameA.m_Data);
            RPCWireDecodeOwnedBlock(*this, stream, m_NameB.m_Size, m_NameB.m_Data);
        }
    }
    // Retail calls SinglePlayer() a second time here (RC 06b3f466, RS 06bddc14).
    if (SinglePlayer()) {
        const unsigned int present = static_cast<unsigned int>(m_Flags);
        if ((present & (m_MaskRelationsByte | m_MaskRelationsWord)) != 0) {
            unsigned int count;
            if ((present & m_MaskRelationsWord) != 0) {
                unsigned short word;
                if (!stream.Get(&word, 2u)) return m_MarshalError;
                count = word;
            } else {
                unsigned char byte;
                if (!stream.Get(&byte, 1u)) return m_MarshalError;
                count = byte;
            }
            for (unsigned int index = 0; index < count; ++index) {
                ::Reputation::Relation* relation = static_cast< ::Reputation::Relation*>(
                    ::operator new(sizeof(::Reputation::Relation), std::nothrow));
                if (!stream.Get(&relation->Feeling, 4u)) return m_MarshalError;
                if (!stream.Get(&relation->GroupId, 4u)) return m_MarshalError;
                m_Relations.push_back(relation);
            }
        }
    } else {
        if (!stream.Get(&m_Attitude, 4u)) return m_MarshalError;
    }
    m_MarshalError = 0;
    return stream.Finish(outLength, false);
}

// RC 06b3f7c0 / RS 06bddf70: both values through operator<<(unsigned).
void CServerSetReputationPacket::Dump(std::ostream& out) const {
    out << "   Target     : " << m_Target << "\n";
    out << "   Affiliation: " << m_Affiliation << "\n";
}

// --- 0x2b SETGROUPFEELINGS ---

// RC 06b43870 / RS (06bdcf40's body).
CServerSetGroupFeelingsPacket::~CServerSetGroupFeelingsPacket() {
    for (std::list< ::Reputation::Relation*>::iterator it = m_Relations.begin();
        it != m_Relations.end(); ++it) {
        if (*it != nullptr) ::operator delete(*it);
    }
    if (m_Name != nullptr) ::operator delete(m_Name);
    m_Relations.clear();
}

// RC 06b43920.
void CServerSetGroupFeelingsPacket::SetName(const char* source, unsigned int size) {
    if (m_Name != nullptr) ::operator delete(m_Name);
    m_Name = static_cast<char*>(::operator new(size, std::nothrow));
    std::strncpy(m_Name, source, size);
    m_NameSize = size;
}

// RC 06b43960 / RS 06bdcfa0. No count is written (see the class comment); the relation
// walk runs only when the low word of the list size is non-zero and skips null entries.
unsigned int CServerSetGroupFeelingsPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_NameSize, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (m_NameSize > 0) {                                                // unsigned
        if (!stream.PutBlock(m_Name, m_NameSize)) return PACKET_ENCODE_OVERFLOW;
    }
    if (static_cast<unsigned short>(m_Relations.size()) > 0) {
        for (std::list< ::Reputation::Relation*>::const_iterator it = m_Relations.begin();
            it != m_Relations.end(); ++it) {
            const ::Reputation::Relation* relation = *it;
            if (relation == nullptr) continue;
            if (!stream.PutFloat(relation->Feeling)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&relation->GroupId, 4u)) return PACKET_ENCODE_OVERFLOW;
        }
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b43b10 / RS 06bdd150. The name: RC checks the room first and returns 5 on a failed
// allocation; RS allocates first with no null test in retail; the port tests the room first.
// Then a u16 count the encoder never writes (reproduced on purpose) and per relation an
// untested new(8) (retail leaks it on a failure; the port links it first).
unsigned int CServerSetGroupFeelingsPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_NameSize, 4u)) return m_MarshalError;
    // The receiver copies m_NameSize bytes into the 16-byte name of ServerSetGroupFeelingsInfo
    // (strncpy, RS 06bd16c9..06bd16e1, a stack field). The port fails a larger size.
    if (m_NameSize > sizeof(ServerSetGroupFeelingsInfo::name)) {
        m_MarshalError = PACKET_DECODE_OVERRUN;
        return m_MarshalError;
    }
    if (m_NameSize > 0) {
        if (!RPCWireFits(*this, m_NameSize)) m_MarshalError = PACKET_DECODE_OVERRUN;
        if (m_MarshalError != 0) return m_MarshalError;
        m_Name = static_cast<char*>(::operator new(m_NameSize, std::nothrow));
        if (m_Name == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(m_Name, m_NameSize)) return m_MarshalError;
    }
    unsigned short count;
    if (!stream.Get(&count, 2u)) return m_MarshalError;
    for (unsigned short index = 0; index < count; ++index) {
        ::Reputation::Relation* relation = static_cast< ::Reputation::Relation*>(
            ::operator new(sizeof(::Reputation::Relation), std::nothrow));
        // Linked first (retail links it after both fields and leaks it on a failure).
        m_Relations.push_back(relation);
        if (!stream.Get(&relation->Feeling, 4u)) return m_MarshalError;
        if (!stream.Get(&relation->GroupId, 4u)) return m_MarshalError;
    }
    return stream.Finish(outLength, false);
}

// --- 0x2c CREATEMINE ---
static_assert(sizeof(CServerCreateMinePacket) == 0x68, "CREATEMINE is operator new(0x68)");

// RC 06b4a9e0 / RS 06be5500.
CServerCreateMinePacket::CServerCreateMinePacket() : CDAPacket(FLPACKET_SERVER_CREATEMINE) {
    m_ObjID = 0;
    m_ArchetypeNickname = 0;
    m_OwnerID = 0;
    m_SubObjID = 0;
    m_Orientation.w = 1.0f;
    m_Orientation.x = 0.0f;
    m_Orientation.y = 0.0f;
    m_Orientation.z = 0.0f;
    m_Position.x = 0.0f;
    m_Position.y = 0.0f;
    m_Position.z = 0.0f;
    m_Velocity.x = 0.0f;
    m_Velocity.y = 0.0f;
    m_Velocity.z = 0.0f;
    m_AngularVelocity.x = 0.0f;
    m_AngularVelocity.y = 0.0f;
    m_AngularVelocity.z = 0.0f;
    m_OwnerPlayer = 0;
}

// RC 06b5d740 / RS 06bf16c0. The small id is computed before its reservation; the last three
// blocks (integer copies) go out only in single player.
unsigned int CServerCreateMinePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjID, 4u)) return PACKET_ENCODE_OVERFLOW;
    const unsigned short smallID = Archetype::LargeIDToSmallID(m_ArchetypeNickname);
    if (!stream.Put(&smallID, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_OwnerID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SubObjID, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Position, 12u)) return PACKET_ENCODE_OVERFLOW;
    if (SinglePlayer()) {
        if (!stream.Put(&m_Orientation, 16u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_Velocity, 12u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_AngularVelocity, 12u)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5da40 / RS 06bf19c0. m_OwnerPlayer (+0x44) is zeroed right before the end helper, on
// both single-player paths.
unsigned int CServerCreateMinePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjID, 4u)) return m_MarshalError;
    unsigned short smallID;
    if (!stream.Get(&smallID, 2u)) return m_MarshalError;
    m_ArchetypeNickname = Archetype::SmallIDToLargeID(smallID);
    if (!stream.Get(&m_OwnerID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_SubObjID, 2u)) return m_MarshalError;
    if (!stream.Get(&m_Position, 12u)) return m_MarshalError;
    if (SinglePlayer()) {
        if (!stream.Get(&m_Orientation, 16u)) return m_MarshalError;
        if (!stream.Get(&m_Velocity, 12u)) return m_MarshalError;
        if (!stream.Get(&m_AngularVelocity, 12u)) return m_MarshalError;
    }
    m_OwnerPlayer = 0;
    return stream.Finish(outLength, false);
}

// --- 0x3d REMOTEOBJECTCARGOUPDATE ---

// RC 06b454c0 / RS 06bda7f0. The equipment helper's non-zero result is returned as is.
unsigned int CServerRemoteObjectCargoUpdatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Flag, 1u)) return PACKET_ENCODE_OVERFLOW;
    const unsigned int result = EncodeEquipment(stream);
    if (result != 0) return result;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b455f0 / RS 06bda920.
unsigned int CServerRemoteObjectCargoUpdatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Flag, 1u)) return m_MarshalError;
    const unsigned int result = DecodeEquipment(stream);
    if (result != 0) return result;
    return stream.Finish(outLength, false);
}

// ===== end SERVER 0x20..0x3f =====

// ===== SERVER 0x40..0x5b =====
// Bodies compiled into both DLLs. Encoder header helper RC 06b4e740 / RS 06bebe50, stats
// RC 06b4ecd0 / RS 06bec3b0. Encode failures return 0x16, decode failures 0x17.

// --- 0x41 BURNFUSE ---
// RC ctor 06b4c750 / RS 06be7350.
CServerBurnFusePacket::CServerBurnFusePacket()
    : CDAPacket(FLPACKET_SERVER_BURNFUSE), m_SourceID(0), m_ObjectID(0), m_FuseID(0), m_SubObjID(SUBOBJ_ID_NONE),
      m_AtT(0.0f), m_Lifetime(-1.0f), m_Lit(0) {}

// RC 06b62240 / RS 06bf8420. Both floats go through x87.
unsigned int CServerBurnFusePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_SourceID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_FuseID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SubObjID, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_AtT)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_Lifetime)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Lit, 1u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b62440 / RS 06bf8620: the floats are integer moves here.
unsigned int CServerBurnFusePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_SourceID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_FuseID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_SubObjID, 2u)) return m_MarshalError;
    if (!stream.Get(&m_AtT, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Lifetime, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Lit, 1u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x44 REQUEST_RETURNED ---
// RC 06b5a540 / RS 06bf2a20: 7 body bytes, no padding byte.
unsigned int CServerRequestReturnedPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_RequestType, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Response, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_DockPort, 1u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5a6b0 / RS 06bf2b90.
unsigned int CServerRequestReturnedPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_RequestType, 1u)) return m_MarshalError;
    if (!stream.Get(&m_Response, 1u)) return m_MarshalError;
    if (!stream.Get(&m_DockPort, 1u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x45 SET_MISSION_MESSAGE ---
// RC 06b4b860 / RS 06be6380 (scalar deleting dtors 06b4b840 / 06be6360).
CServerSetMissionMessagePacket::~CServerSetMissionMessagePacket() {
    if (m_TextData != nullptr) ::operator delete(m_TextData);
}

// RC 06b5fc90 / RS 06bf44e0: the block goes out even when m_TextSize is 0.
unsigned int CServerSetMissionMessagePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_Type, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TextSize, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_TextData, m_TextSize)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5fde0 / RS 06bf4630.
unsigned int CServerSetMissionMessagePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_Type, 4u)) return m_MarshalError;
    // RS 06bf46a2 / 06bf46ac: the block helper's status is discarded and 0 is stored over
    // m_MarshalError, so an overrunning block decodes as success. The port returns the helper's
    // failure.
    const unsigned int result = RPCWireDecodeOwnedBlock(*this, stream, m_TextSize, m_TextData);
    if (result != 0) return result;
    return stream.Finish(outLength, false);
}

// --- 0x46 MARKOBJ ---
// RC 06b5ee40 / RS 06bf3690.
unsigned int CServerMarkObjPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_MarkType, 1u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5ef60 / RS 06bf37b0.
unsigned int CServerMarkObjPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_MarkType, 1u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x47 CFGINTERFACENOTIFICATION ---
// RC 06b5f070 / RS 06bf38c0: the byte travels between the two dwords.
unsigned int CServerCfgInterfaceNotificationPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_NotifType, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Enable, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Param, 4u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5f1c0 / RS 06bf3a10.
unsigned int CServerCfgInterfaceNotificationPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_NotifType, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Enable, 1u)) return m_MarshalError;
    if (!stream.Get(&m_Param, 4u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x4a SETGUIDEDTARGET ---
// RC 06b62ee0 / RS 06bf90c0.
unsigned int CServerSetGuidedTargetPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_GuidedID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TargetID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TargetSubObjID, 2u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b63030 / RS 06bf9210.
unsigned int CServerSetGuidedTargetPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_GuidedID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_TargetID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_TargetSubObjID, 2u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x4b SET_CAMERA ---
// RC ctor 06b4b6c0 / RS 06be61e0: +0x20..+0x28 = 0, +0x2c = 1.0f, +0x30..+0x38 = 0.
CServerSetCameraPacket::CServerSetCameraPacket() : CDAPacket(FLPACKET_SERVER_SET_CAMERA) {
    m_Position.x = 0.0f;
    m_Position.y = 0.0f;
    m_Position.z = 0.0f;
    m_Orientation.w = 1.0f;
    m_Orientation.x = 0.0f;
    m_Orientation.y = 0.0f;
    m_Orientation.z = 0.0f;
}

// RC 06b5f7b0 / RS 06bf4000: m_Position and m_Orientation through the integer copiers 06b3a160 /
// 06b39ec0, the two floats through x87.
unsigned int CServerSetCameraPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_Position, 12u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Orientation, 16u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_Fov)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_Aspect)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5f990 / RS 06bf41e0: all integer copies.
unsigned int CServerSetCameraPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_Position, 12u)) return m_MarshalError;
    if (!stream.Get(&m_Orientation, 16u)) return m_MarshalError;
    if (!stream.Get(&m_Fov, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Aspect, 4u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x51 USE_ITEM ---
// RC 06b63850 / RS 06bf9a00.
unsigned int CServerUseItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_EquipID, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Count, 2u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b639a0 / RS 06bf9b50.
unsigned int CServerUseItemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_EquipID, 2u)) return m_MarshalError;
    if (!stream.Get(&m_Count, 2u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x53 FORMATION_UPDATE ---
// RC ctor 06b4d010 / RS 06be7c30: all four dwords zero.
CServerFormationUpdatePacket::CServerFormationUpdatePacket()
    : CDAPacket(FLPACKET_SERVER_FORMATION_UPDATE), m_LeaderID(0) {
    m_Offset.x = 0.0f;
    m_Offset.y = 0.0f;
    m_Offset.z = 0.0f;
}

// RC 06b63d60 / RS 06bfa330: m_Offset through the integer copier 06b3a160.
unsigned int CServerFormationUpdatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_LeaderID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Offset, 12u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b63eb0 / RS 06bfa480.
unsigned int CServerFormationUpdatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_LeaderID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Offset, 12u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x55 OBJECTCARGOUPDATE ---
// RC ctor 06b4d160 / RS 06be7da0.
CServerObjectCargoUpdatePacket::CServerObjectCargoUpdatePacket()
    : CDAPacket(FLPACKET_SERVER_OBJECTCARGOUPDATE), m_ObjectID(0), m_ArchID(0), m_EquipID(0), m_Count(1), m_Status(1.0f),
      m_Mission(0) {}

// RC 06b64040 / RS 06bfb4c0. m_Status goes through x87.
unsigned int CServerObjectCargoUpdatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ArchID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_EquipID, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Count, 2u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_Status)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Mission, 1u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b64210 / RS 06bfb690.
unsigned int CServerObjectCargoUpdatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_ArchID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_EquipID, 2u)) return m_MarshalError;
    if (!stream.Get(&m_Count, 2u)) return m_MarshalError;
    if (!stream.Get(&m_Status, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Mission, 1u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x57 SET_MUSIC ---
// RC 06b645b0 / RS 06bfba30. The float goes through x87.
unsigned int CServerSetMusicPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_SpaceMusic, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_DangerMusic, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_BattleMusic, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_OverrideMusic, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_NoLoop, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_Fade)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b64780 / RS 06bfbc00.
unsigned int CServerSetMusicPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_SpaceMusic, 4u)) return m_MarshalError;
    if (!stream.Get(&m_DangerMusic, 4u)) return m_MarshalError;
    if (!stream.Get(&m_BattleMusic, 4u)) return m_MarshalError;
    if (!stream.Get(&m_OverrideMusic, 4u)) return m_MarshalError;
    if (!stream.Get(&m_NoLoop, 1u)) return m_MarshalError;
    if (!stream.Get(&m_Fade, 4u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x4d LOADHINT ---
// RC 06b42f00 / RS 06bdbc10.
CServerLoadHintPacket::~CServerLoadHintPacket() {
    if (m_Data != nullptr) {
        ::operator delete(m_Data);
        m_Data = nullptr;
    }
}

// RC 06b42f40 (SendServerLoadHint's setter): no null test; a block already held is not released.
void CServerLoadHintPacket::SetData(const unsigned char* inData, unsigned int inSize) {
    m_Data = static_cast<unsigned char*>(::operator new(inSize, std::nothrow));
    std::memcpy(m_Data, inData, inSize);
    m_Size = inSize;
}

// RC 06b42f90 / RS 06bdbca0.
unsigned int CServerLoadHintPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_Size, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Kind, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_Data, m_Size)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b430e0: the body is checked without committing (0x17); a failed allocation returns 5.
// RS 06bdbdf0: no prior check in retail and no null test. A block already held is overwritten.
unsigned int CServerLoadHintPacket::Decode(const unsigned char* buffer,
    unsigned int inSize, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), inSize);
    if (!stream.Get(&m_Size, 4u)) return m_MarshalError;
    if (!stream.Get(&m_Kind, 4u)) return m_MarshalError;
    if (!RPCWireFits(*this, m_Size)) m_MarshalError = PACKET_DECODE_OVERRUN;
    if (m_MarshalError != 0) return m_MarshalError;
    m_Data = static_cast<unsigned char*>(::operator new(m_Size, std::nothrow));
    if (m_Data == nullptr) return PACKET_NO_MEMORY;
    if (!stream.Get(m_Data, m_Size)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x4e SETDIRECTIVE ---

// The field-wise copy of PayloadServerSetDirective that retail repeats in four places: its
// operator= (RC 06b43710 / RS 06bdc400), the sender 06b35f40, and the decoders 06b434d0 /
// 06bdc1c0. Every field from +0x00 to +0x90 by integer moves; the padding bytes +0x09..+0x0b
// and +0x91..+0x93 are never written.
static void RPCServerCopyDirectiveFields(void* destination, const void* source) {
    unsigned char* dst = static_cast<unsigned char*>(destination);
    const unsigned char* src = static_cast<const unsigned char*>(source);
    std::memcpy(dst, src, 0x09u);
    std::memcpy(dst + 0x0cu, src + 0x0cu, 0x85u);
}

// RC 06b4aca0 / RS 06be57c0: +0x00 and the padding stay as operator new left them.
CServerSetDirectivePacket::CServerSetDirectivePacket() : CDAPacket(FLPACKET_SERVER_SETDIRECTIVE) {
    m_Directive.Field_0x04 = 0;
    m_Directive.dockApproachCleared = 0;
    m_Directive.delaySeconds = 0.0f;
    m_Directive.dockObjectID = 0;
    m_Directive.dockSecondaryObjectID = 0;
    m_Directive.dockPortIndex = -1;
    m_Directive.proxTargetID = 0;
    m_Directive.proxNearDist = 0.0f;
    m_Directive.proxFarDist = 0.0f;
    m_Directive.followTargetID = 0;
    m_Directive.followDistance = 0.0f;
    m_Directive.followOffset.x = 0.0f;
    m_Directive.followOffset.y = 0.0f;
    m_Directive.followOffset.z = 0.0f;
    m_Directive.followEngageRange = 0.0f;
    m_Directive.gotoMode = 3;
    m_Directive.gotoDestination.x = 0.0f;
    m_Directive.gotoDestination.y = 0.0f;
    m_Directive.gotoDestination.z = 0.0f;
    m_Directive.gotoTargetID = 0;
    m_Directive.splineP1 = RPCDirectiveBlock{0u, 0u, 0u};
    m_Directive.splineP2 = RPCDirectiveBlock{0u, 0u, 0u};
    m_Directive.splineP0 = RPCDirectiveBlock{0u, 0u, 0u};
    m_Directive.splineP3 = RPCDirectiveBlock{0u, 0u, 0u};
    m_Directive.gotoRange = 0.0f;
    m_Directive.gotoSpeed = 0.0f;
    m_Directive.gotoFlyThrough = 0;
    m_Directive.Field_0x8d = 0;
    m_Directive.gotoCruise = 0;
    m_Directive.gotoNoCruise = 0;
    m_Directive.gotoDisableAvoidance = 0;
}

// The copy inlined in the sender RC 06b35f40 (source -> packet +0x20).
void CServerSetDirectivePacket::SetDirective(const PayloadServerSetDirective& source) {
    RPCServerCopyDirectiveFields(&m_Directive, &source);
}

// RC 06b43270 / RS 06bdbf60: one 0x94-byte reservation; retail copies the record to a stack
// temporary field by field and assigns it to the buffer with operator=, which writes the same
// bytes as the direct field copy here.
unsigned int CServerSetDirectivePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Reserve(0x94u, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    unsigned char* cached = MarshalBuffer();
    RPCServerCopyDirectiveFields(cached, &m_Directive);
    SetMarshalBuffer(cached + 0x94u);
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b434d0 / RS 06bdc1c0 (identical): one 0x94-byte reservation and the field copy.
unsigned int CServerSetDirectivePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Reserve(0x94u, PACKET_DECODE_OVERRUN)) return m_MarshalError;
    RPCServerCopyDirectiveFields(&m_Directive, MarshalBuffer());
    stream.CommitReadPointer(0x94u);
    return stream.Finish(outLength, false);
}

// --- 0x52 PLAYERLIST ---

// RC 06b466a0 / RS 06bf9f40. Retail clears m_PlayerID, then frees m_Name when set and clears
// the pointer.
CServerPlayerListPacket::~CServerPlayerListPacket() {
    m_PlayerID = 0;
    if (m_Name != nullptr) {
        std::free(m_Name);
        m_Name = nullptr;
    }
}

// RC 06b466f0 (the setter all three senders call); the _wcsdup result is not null-tested.
void CServerPlayerListPacket::SetEntry(const wchar_t* inName, unsigned int inPlayerID) {
    m_PlayerID = inPlayerID;
    if (m_Name != nullptr) {
        std::free(m_Name);
        m_Name = nullptr;
    }
    if (inName != nullptr) {
        m_Name = _wcsdup(inName);
    }
}

// RC 06b46730 / RS 06bf9fb0 (identical): m_Kind, m_PlayerID, the byte +0x2c, then the
// character count as one byte -- the low byte of wcslen + 1 (it wraps for 255+ characters),
// 0 for a null m_Name -- and, when it is not 0, count * 2 bytes from m_Name.
unsigned int CServerPlayerListPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_Kind, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_PlayerID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_AlreadyPresent, 1u)) return PACKET_ENCODE_OVERFLOW;
    unsigned char count = 0;
    if (m_Name != nullptr) {
        count = static_cast<unsigned char>(std::wcslen(m_Name) + 1u);
    }
    if (!stream.Put(&count, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (count != 0) {
        if (!stream.PutBlock(m_Name, static_cast<unsigned int>(count) * 2u)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b46900 / RS 06bfa180. A zero count leaves m_Name as it was. RC checks the body without
// committing (0x17) before malloc; RS has no prior check in retail. No null test of malloc's
// result, and a m_Name already held is overwritten, not freed.
unsigned int CServerPlayerListPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_Kind, 4u)) return m_MarshalError;
    if (!stream.Get(&m_PlayerID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_AlreadyPresent, 1u)) return m_MarshalError;
    unsigned char count = 0;
    if (!stream.Get(&count, 1u)) return m_MarshalError;
    if (count != 0) {
        const unsigned int bytes = static_cast<unsigned int>(count) * 2u;
        // RC checks the body without committing (0x17) before malloc; RS has no prior check in
        // retail. The port tests the room before allocating in both builds.
        if (!RPCWireFits(*this, bytes)) m_MarshalError = PACKET_DECODE_OVERRUN;
        if (m_MarshalError != 0) return m_MarshalError;
        m_Name = static_cast<wchar_t*>(std::malloc(bytes));
        if (!stream.Get(m_Name, bytes)) return m_MarshalError;
        // SendServerPlayerListAdd (freelancer.exe 005a63b6) runs wcslen on the name; retail does
        // not terminate it. The port fails a name whose last character is not 0.
        if (m_Name[count - 1] != L'\0') {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
    }
    return stream.Finish(outLength, false);
}

// --- 0x48 SETCOLLISIONGROUPS ---

// RC 06b3a360 (SendServerSetCollisionGroups's setter): the list's operator=.
void CServerSetCollisionGroupsPacket::SetGroups(const std::list<CollisionGroupDesc>& source) {
    m_Groups = source;
}

// RC 06b62b20 / RS 06bf8d00; payload helper RC 06b3a180 / RS 06bda4e0, whose nonzero return is
// returned as is.
unsigned int CServerSetCollisionGroupsPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned int result = RPCWireEncodeCollisionGroups(stream, m_Groups);
    if (result != 0) return result;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b62bf0 / RS 06bf8dd0; payload helper RC 06b3a230 / RS 06bda590, whose nonzero return is
// returned as is.
unsigned int CServerSetCollisionGroupsPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    const unsigned int result = RPCWireDecodeCollisionGroups(*this, stream, m_Groups);
    if (result != 0) return result;
    return stream.Finish(outLength, false);
}

// --- 0x4f SENDCOMM ---

// The one-byte quantizer of +0x70: float * float 0.1f (RC 06b6e944 / RS 06c0e278) * double
// 255.0 (RC 06b6e390 / RS 06c0e270), truncating _ftol, low byte. Its inverse: the byte
// zero-extended * double 2/51 (RC 06b6e948 / RS 06c0e280, 3fa41414'14141414).
static const float RPC_SERVER_SEND_COMM_TENTH = 0.1f;
static const double RPC_SERVER_SEND_COMM_SCALE_255 = 255.0;
static const double RPC_SERVER_SEND_COMM_EXPAND = 2.0 / 51.0;

static unsigned char RPCServerSendCommQuantize(const float* value) {
    unsigned short oldControl;
    unsigned short truncateControl;
    __int64 quantized;
    __asm {
        mov ecx, value
        fld dword ptr [ecx]
        fmul dword ptr RPC_SERVER_SEND_COMM_TENTH
        fmul qword ptr RPC_SERVER_SEND_COMM_SCALE_255
        fnstcw oldControl
        mov ax, oldControl
        or ax, 0c00h
        mov truncateControl, ax
        fldcw truncateControl
        fistp qword ptr quantized
        fldcw oldControl
    }
    return static_cast<unsigned char>(quantized);
}

static void RPCServerSendCommExpand(unsigned char encoded, float* value) {
    const int widened = static_cast<int>(encoded);
    __asm {
        mov ecx, value
        fild dword ptr widened
        fmul qword ptr RPC_SERVER_SEND_COMM_EXPAND
        fstp dword ptr [ecx]
    }
}

// RC 06b4cd10 / RS 06be7910.
CServerSendCommPacket::CServerSendCommPacket()
    : CDAPacket(FLPACKET_SERVER_SENDCOMM), m_TextIDs(nullptr), m_ReceiverIsOwnShip(1) {
    m_Body.PartIds[0] = 0;
    m_Body.PartIds[1] = 0;
    m_Body.PartIds[2] = 0;
    m_Body.PartIds[3] = 0;
    m_Body.AccessoryCount = 0;
}

// RC 06b4cd70 / RS 06be7970.
CServerSendCommPacket::~CServerSendCommPacket() {
    if (m_TextIDs != nullptr) ::operator delete(m_TextIDs);
    // Retail clears the pointer whether or not it was deleted (RC 06b4cd89, RS 06be7989).
    m_TextIDs = nullptr;
}

// RC 06b63190 / RS 06bf9370 (they differ only in the constant addresses). Part ids 2 and 3
// are not sent. The accessory loop is bounded by the signed count alone, re-read each pass:
// counts above 8 read on past AccessoryIds into the fields that follow and, from 15 on, past
// the packet (as retail does). The extra-array loop is bounded by the signed byte. The
// quantized byte is computed before its reservation.
unsigned int CServerSendCommPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_SenderID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ReceiverID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_VoiceID, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ReceiverIsOwnShip, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (m_ReceiverIsOwnShip != 0) {
        if (!stream.Put(&m_Body.PartIds[0], 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_Body.PartIds[1], 4u)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char countByte = static_cast<unsigned char>(m_Body.AccessoryCount);
        if (!stream.Put(&countByte, 1u)) return PACKET_ENCODE_OVERFLOW;
        const unsigned int* ids = &m_Body.AccessoryIds[0];
        for (int index = 0; index < static_cast<int>(m_Body.AccessoryCount); ++index) {
            if (!stream.Put(&ids[index], 4u)) return PACKET_ENCODE_OVERFLOW;
        }
    }
    if (!stream.Put(&m_CaptionIDs, 4u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TextCount, 1u)) return PACKET_ENCODE_OVERFLOW;
    for (int index = 0; index < static_cast<int>(m_TextCount); ++index) {
        if (!stream.Put(&m_TextIDs[index], 4u)) return PACKET_ENCODE_OVERFLOW;
    }
    const unsigned short lowWord = static_cast<unsigned short>(m_PermutationIDs);
    if (!stream.Put(&lowWord, 2u)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char quantized = RPCServerSendCommQuantize(&m_Duration);
    if (!stream.Put(&quantized, 1u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b634b0 / RS 06bf9690. With the costume byte set: part ids 2 and 3 zeroed, and the
// accessory loop bounded by AccessoryCount re-read each pass -- counts 9..255 wrote on past
// AccessoryIds in retail (the ninth id lands on AccessoryCount and becomes the new bound); the
// port fails them. A held extra array is replaced by new((signed) count * 4): RC checks that
// size without committing (0x17) and returns 5 when new fails; RS does neither in retail; the
// port checks in both. The last byte is expanded through x87 into +0x70.
unsigned int CServerSendCommPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_SenderID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_ReceiverID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_VoiceID, 4u)) return m_MarshalError;
    if (!stream.Get(&m_ReceiverIsOwnShip, 1u)) return m_MarshalError;
    if (m_ReceiverIsOwnShip != 0) {
        if (!stream.Get(&m_Body.PartIds[0], 4u)) return m_MarshalError;
        if (!stream.Get(&m_Body.PartIds[1], 4u)) return m_MarshalError;
        m_Body.PartIds[2] = 0;
        m_Body.PartIds[3] = 0;
        unsigned char countByte = 0;
        if (!stream.Get(&countByte, 1u)) return m_MarshalError;
        // Retail stores the byte and reads that many ids into the eight AccessoryIds, re-reading
        // the bound from the packet (RS 06bf9800, 06bf9839): the ninth id becomes the bound. The
        // port fails a count above the eight slots.
        if (countByte > RPC_COSTUME_ACCESSORY_SLOTS) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        m_Body.AccessoryCount = countByte;
        unsigned int* ids = &m_Body.AccessoryIds[0];
        for (int index = 0; index < static_cast<int>(m_Body.AccessoryCount); ++index) {
            if (!stream.Get(&ids[index], 4u)) return m_MarshalError;
        }
    } else {
        m_Body.PartIds[0] = 0;
        m_Body.PartIds[1] = 0;
        m_Body.PartIds[2] = 0;
        m_Body.PartIds[3] = 0;
        m_Body.AccessoryCount = 0;
    }
    if (!stream.Get(&m_CaptionIDs, 4u)) return m_MarshalError;
    if (!stream.Get(&m_TextCount, 1u)) return m_MarshalError;
    // The game copies the ids into a record of sixteen (freelancer.exe 0053c044) with no bound.
    // The port fails a count above sixteen; a negative count fails the room test below.
    if (m_TextCount > RPC_COMM_TEXT_ID_SLOTS) {
        m_MarshalError = PACKET_DECODE_OVERRUN;
        return m_MarshalError;
    }
    const unsigned int extraBytes = static_cast<unsigned int>(static_cast<int>(m_TextCount)) * 4u;
    // RC checks the size without committing (0x17) and returns 5 on a failed allocation; RS
    // allocates without a check and without a null test in retail. The port follows RC.
    if (!RPCWireFits(*this, extraBytes)) m_MarshalError = PACKET_DECODE_OVERRUN;
    if (m_MarshalError != 0) return m_MarshalError;
    if (m_TextIDs != nullptr) ::operator delete(m_TextIDs);
    m_TextIDs = static_cast<unsigned int*>(::operator new(extraBytes, std::nothrow));
    if (m_TextIDs == nullptr) return PACKET_NO_MEMORY;
    for (int index = 0; index < static_cast<int>(m_TextCount); ++index) {
        if (!stream.Get(&m_TextIDs[index], 4u)) return m_MarshalError;
    }
    unsigned short lowWord = 0;
    if (!stream.Get(&lowWord, 2u)) return m_MarshalError;
    m_PermutationIDs = lowWord;
    unsigned char quantized = 0;
    if (!stream.Get(&quantized, 1u)) return m_MarshalError;
    RPCServerSendCommExpand(quantized, &m_Duration);
    return stream.Finish(outLength, false);
}

// --- 0x54 MISCOBJUPDATE ---

// RC 06b4d0b0 / RS 06be7cd0.
CServerMiscObjUpdatePacket::CServerMiscObjUpdatePacket()
    : CDAPacket(FLPACKET_SERVER_MISCOBJUPDATE), m_Flags(0), m_PlayerID(0), m_ObjectID(0), m_Rank(0),
      m_SystemID(0), m_GroupID(0), m_MissionID(0), m_MissionSetBy(0), Field_0x50(0),
      m_Affiliation(kNoAffiliation), m_IDCount(0) {}

// RC 06b45830.
void CServerMiscObjUpdatePacket::SetObjectID(unsigned int value) {
    m_Flags |= MISC_OBJ_UPDATE_FLAG_OBJECT_ID;
    m_ObjectID = value;
}

// RC 06b45840.
void CServerMiscObjUpdatePacket::SetPlayerID(unsigned int value) {
    m_Flags |= MISC_OBJ_UPDATE_FLAG_PLAYER_ID;
    m_PlayerID = value;
}

// RC 06b45850.
void CServerMiscObjUpdatePacket::SetAffiliation(unsigned int value) {
    m_Flags |= MISC_OBJ_UPDATE_FLAG_AFFILIATION;
    m_Affiliation = value;
}

// RC 06b45860.
void CServerMiscObjUpdatePacket::SetGroupID(unsigned int value) {
    m_Flags |= MISC_OBJ_UPDATE_FLAG_GROUP_ID;
    m_GroupID = value;
}

// RC 06b45870.
void CServerMiscObjUpdatePacket::SetMission(unsigned int inMissionID, unsigned int inMissionSetBy) {
    m_Flags |= MISC_OBJ_UPDATE_FLAG_MISSION;
    m_MissionID = inMissionID;
    m_MissionSetBy = inMissionSetBy;
}

// RC 06b45890 (VC6 basic_string<unsigned short>::assign).
void CServerMiscObjUpdatePacket::SetText(const std::wstring& source) {
    m_Flags |= MISC_OBJ_UPDATE_FLAG_TEXT;
    m_Text.assign(source);
}

// RC 06b45a40.
void CServerMiscObjUpdatePacket::SetSystemID(unsigned int value) {
    m_Flags |= MISC_OBJ_UPDATE_FLAG_SYSTEM_ID;
    m_SystemID = value;
}

// RC 06b45a50.
void CServerMiscObjUpdatePacket::SetRank(unsigned short value) {
    m_Flags |= MISC_OBJ_UPDATE_FLAG_RANK;
    m_Rank = value;
}

// RC 06b45a60: m_IDCount keeps the low byte of the size.
void CServerMiscObjUpdatePacket::AddID(unsigned int id) {
    m_Flags |= MISC_OBJ_UPDATE_FLAG_IDS;
    m_IDs.push_back(id);
    m_IDCount = static_cast<unsigned char>(m_IDs.size());
}

// RC 06b45aa0 / RS 06bfa8e0 (identical). The text length is the low word of the string's
// length, and that many characters are copied (the reservation is made for 0 as well); the
// id loop walks the vector, not m_IDCount.
unsigned int CServerMiscObjUpdatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_Flags, 2u)) return PACKET_ENCODE_OVERFLOW;
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_OBJECT_ID) != 0) {
        if (!stream.Put(&m_ObjectID, 4u)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0) {
        if (!stream.Put(&m_PlayerID, 4u)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0) {
        if (!stream.Put(&m_GroupID, 4u)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0) {
        if (!stream.Put(&m_MissionID, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_MissionSetBy, 4u)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0) {
        const unsigned short length = static_cast<unsigned short>(m_Text.size());
        if (!stream.Put(&length, 2u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(m_Text.c_str(), static_cast<unsigned int>(length) * 2u)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0) {
        if (!stream.Put(&m_Affiliation, 4u)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0) {
        if (!stream.Put(&m_Rank, 2u)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0) {
        if (!stream.Put(&m_SystemID, 4u)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0) {
        if (!stream.Put(&m_IDCount, 1u)) return PACKET_ENCODE_OVERFLOW;
        for (std::vector<unsigned int>::const_iterator it = m_IDs.begin(); it != m_IDs.end(); ++it) {
            if (!stream.Put(&*it, 4u)) return PACKET_ENCODE_OVERFLOW;
        }
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b45e40 / RS 06bfac80, the same order as Encode. The text goes through a malloc'd buffer
// of length + 1 characters and is assigned up to the first null. RC checks the length
// (characters counted as bytes, not * 2) without committing (0x17) and returns 5 when malloc
// fails; RS does neither in retail. Retail leaks the buffer when the characters overrun the
// block; the port frees it. The ids are appended (the vector is not cleared first); m_IDCount,
// re-read each pass, bounds the loop.
unsigned int CServerMiscObjUpdatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_Flags, 2u)) return m_MarshalError;
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_OBJECT_ID) != 0) {
        if (!stream.Get(&m_ObjectID, 4u)) return m_MarshalError;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0) {
        if (!stream.Get(&m_PlayerID, 4u)) return m_MarshalError;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0) {
        if (!stream.Get(&m_GroupID, 4u)) return m_MarshalError;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0) {
        if (!stream.Get(&m_MissionID, 4u)) return m_MarshalError;
        if (!stream.Get(&m_MissionSetBy, 4u)) return m_MarshalError;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0) {
        unsigned short length = 0;
        if (!stream.Get(&length, 2u)) return m_MarshalError;
        // RC counts the characters as bytes in this test (retail RC 06b45e40); the port keeps
        // that count and tests it in both builds (the 2 * length read below fails on its own).
        if (!RPCWireFits(*this, length)) m_MarshalError = PACKET_DECODE_OVERRUN;
        if (m_MarshalError != 0) return m_MarshalError;
        // The RS copy has no null test.
        wchar_t* chars = static_cast<wchar_t*>(std::malloc(static_cast<unsigned int>(length) * 2u + 2u));
        if (chars == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(chars, static_cast<unsigned int>(length) * 2u)) {
            std::free(chars);
            return m_MarshalError;
        }
        chars[length] = 0;
        m_Text.assign(chars, std::wcslen(chars));
        std::free(chars);
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0) {
        if (!stream.Get(&m_Affiliation, 4u)) return m_MarshalError;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0) {
        if (!stream.Get(&m_Rank, 2u)) return m_MarshalError;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0) {
        if (!stream.Get(&m_SystemID, 4u)) return m_MarshalError;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0) {
        if (!stream.Get(&m_IDCount, 1u)) return m_MarshalError;
        for (unsigned int index = 0; index < static_cast<unsigned int>(m_IDCount); ++index) {
            unsigned int id = 0;
            if (!stream.Get(&id, 4u)) return m_MarshalError;
            m_IDs.push_back(id);
        }
    }
    return stream.Finish(outLength, false);
}

// --- 0x42 CREATESOLAR ---

// RC 06b4c810 / RS 06be7410: the block occupies +0x20..+0x9b; +0xb0 and +0xb4 are left
// uninitialized.
CServerCreateSolarPacket::CServerCreateSolarPacket()
    : CDAPacket(FLPACKET_SERVER_CREATESOLAR), m_Destructible(0), m_MarkedBy(0), m_NameASize(0), m_NameA(nullptr),
      m_NameBSize(0), m_NameB(nullptr) {}

// RC 06b4c920 / RS 06be7520: m_NameB (+0xac) then m_NameA (+0xa4), neither cleared.
CServerCreateSolarPacket::~CServerCreateSolarPacket() {
    if (m_NameB != nullptr) ::operator delete(m_NameB);
    if (m_NameA != nullptr) ::operator delete(m_NameA);
}

// RC 06b62640 / RS 06bf8820. The block helper's return is discarded; its sticky error stops
// the first byte. The attitude byte is quantized after m_Affiliation is written and before its
// own reservation.
unsigned int CServerCreateSolarPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    RPCServerCreateObjectEncode(*this, stream, m_Object);
    if (!stream.Put(&m_Destructible, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_MarkedBy, 1u)) return PACKET_ENCODE_OVERFLOW;
    if (!SinglePlayer()) {
        if (!stream.Put(&m_Affiliation, 4u)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char quantized = RPCServerQuantize127(&m_Attitude);
        if (!stream.Put(&quantized, 1u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_NameASize, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(m_NameA, m_NameASize)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_NameBSize, 4u)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(m_NameB, m_NameBSize)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b62900 / RS 06bf8ae0. The block helper's return is discarded. Outside single player the
// two name blocks (RC 06b4eb30 / RS 06bec240) have their status discarded and 0 is stored over
// m_MarshalError (RS 06bf8c2d), so an overrunning name block decodes as success in retail. The
// port returns the failure.
unsigned int CServerCreateSolarPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    RPCServerCreateObjectDecode(*this, stream, m_Object);
    if (!stream.Get(&m_Destructible, 1u)) return m_MarshalError;
    if (!stream.Get(&m_MarkedBy, 1u)) return m_MarshalError;
    if (!SinglePlayer()) {
        if (!stream.Get(&m_Affiliation, 4u)) return m_MarshalError;
        unsigned char quantized = 0;
        if (!stream.Get(&quantized, 1u)) return m_MarshalError;
        RPCServerExpand127(quantized, &m_Attitude);
        unsigned int result = RPCWireDecodeOwnedBlock(*this, stream, m_NameASize, m_NameA);
        if (result != 0) return result;
        result = RPCWireDecodeOwnedBlock(*this, stream, m_NameBSize, m_NameB);
        if (result != 0) return result;
    }
    return stream.Finish(outLength, false);
}

// ===== end SERVER 0x40..0x5b =====

// ===== SERVER 0x01..0x1f part 2 =====
// 0x03 CHARACTERINFO. RC and RS bodies are identical except the decoder's room checks and
// null tests (RC only, followed by the port). Addresses are RS unless marked.

// RS 06bd4ed0.
void RPCServerCostumeBlockFree(RPCServerCostumeBlock* block) {
    if (block->ids != nullptr) ::operator delete(block->ids);
    ::operator delete(block);
}

CRPCServerCharacterRecord::CRPCServerCharacterRecord()
    : m_IsRestart(0), m_IsAutoSave(0), m_DescripStrID(0), m_TimestampLow(0), m_TimestampHigh(0),
      m_ShipArchetype(0), m_Money(0), m_SystemID(0), m_BaseID(0), m_LocationID(0),
      m_VoiceID(0), m_Rank(0), Field_0x24c(0), m_HullStatusBits(0), m_NumKills(0),
      m_NumMissionFailures(0), m_NumMissionSuccesses(0), m_EquipmentCount(0), m_ComCostume(nullptr), m_BaseCostume(nullptr) {
    m_Name.Buffer[0] = '\0';
}

// 06bdeab2: +0x274, then +0x278; the members follow in reverse declaration order.
CRPCServerCharacterRecord::~CRPCServerCharacterRecord() {
    if (m_ComCostume != nullptr) RPCServerCostumeBlockFree(m_ComCostume);
    if (m_BaseCostume != nullptr) RPCServerCostumeBlockFree(m_BaseCostume);
}

// 06bdea60.
CDAPCharacterInfo::~CDAPCharacterInfo() {
    for (std::list<CRPCServerCharacterRecord*>::iterator it = m_Records.begin();
         it != m_Records.end(); ++it) {
        if (*it != nullptr) delete *it;
    }
}

// RS 06be0281 (m_CharacterName) / 06be02fb (m_Description): the length word in characters is checked; the
// 2*length run is counted (the overflow error is recorded) but NOT tested before the copy, so
// an oversized string is written past the buffer and the next field fails. Reproduced on
// purpose.
static bool RPCServerPutWideText(CRPCWireStream& stream, const std::wstring& text) {
    const unsigned short length = static_cast<unsigned short>(text.size() & 0xffffu);
    if (!stream.Put(&length, 2u)) return false;
    const unsigned int bytes = static_cast<unsigned int>(length) * 2u;
    stream.Reserve(bytes, PACKET_ENCODE_OVERFLOW);
    stream.PutReserved(text.c_str(), bytes);
    return true;
}

// RS 06be0636 (+0x274) and 06be07d6 (+0x278).
static bool RPCServerPutIDBlock(CRPCWireStream& stream, const RPCServerCostumeBlock* block) {
    const unsigned char present = (block != nullptr) ? 1u : 0u;
    if (!stream.Put(&present, 1u)) return false;
    if (block == nullptr) return true;
    if (!stream.Put(&block->body, 4u)) return false;
    if (!stream.Put(&block->head, 4u)) return false;
    if (!stream.Put(&block->leftHand, 4u)) return false;
    if (!stream.Put(&block->rightHand, 4u)) return false;
    if (!stream.Put(&block->count, 4u)) return false;
    // count dwords as one count*4 byte block, checked before the copy.
    return stream.PutBlock(block->ids, static_cast<unsigned int>(block->count) << 2);
}

// RS 06be00e0 / RC 06b41aa0.
unsigned int CDAPCharacterInfo::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    CRPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    // The low byte of the list size.
    const unsigned char count = static_cast<unsigned char>(m_Records.size() & 0xffu);
    if (!stream.Put(&count, 1u)) return PACKET_ENCODE_OVERFLOW;
    // A zero count skips the walk; otherwise the whole ring is walked.
    if (count != 0) {
        for (std::list<CRPCServerCharacterRecord*>::const_iterator it = m_Records.begin();
             it != m_Records.end(); ++it) {
            const CRPCServerCharacterRecord* record = *it;
            if (record == nullptr) continue;
            // An unbounded strlen, truncated to a word.
            const unsigned short nameLength =
                static_cast<unsigned short>(std::strlen(record->m_Name.Buffer));
            if (!stream.Put(&nameLength, 2u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.PutBlock(record->m_Name.Buffer, nameLength)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->m_IsRestart, 1u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->m_IsAutoSave, 1u)) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutWideText(stream, record->m_CharacterName)) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutWideText(stream, record->m_Description)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->m_DescripStrID, 4u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->m_TimestampHigh, 4u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->m_TimestampLow, 4u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->m_ShipArchetype, 4u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->m_Money, 4u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->m_SystemID, 4u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->m_BaseID, 4u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->m_LocationID, 4u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->m_VoiceID, 4u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->m_Rank, 4u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->Field_0x24c, 4u)) return PACKET_ENCODE_OVERFLOW;
            // The hull status crosses the x87 stack.
            if (!stream.PutFloat(*reinterpret_cast<const float*>(&record->m_HullStatusBits)))
                return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->m_NumKills, 4u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->m_NumMissionFailures, 4u)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->m_NumMissionSuccesses, 4u)) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutIDBlock(stream, record->m_ComCostume)) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutIDBlock(stream, record->m_BaseCostume)) return PACKET_ENCODE_OVERFLOW;
            // The stored count byte, then the whole list.
            if (!stream.Put(&record->m_EquipmentCount, 1u)) return PACKET_ENCODE_OVERFLOW;
            if (record->m_Equipment.m_Records != nullptr) {
                for (std::list<RPCServerEquipRecord*>::const_iterator item =
                         record->m_Equipment.m_Records->begin();
                     item != record->m_Equipment.m_Records->end(); ++item) {
                    const RPCServerEquipRecord* equipRecord = *item;
                    if (!stream.Put(&equipRecord->count, 4u)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.PutFloat(equipRecord->health)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->archID, 4u)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->id, 2u)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->equipped, 1u)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->mission, 1u)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->hardpointSize, 2u)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.PutBlock(equipRecord->hardpoint, equipRecord->hardpointSize))
                        return PACKET_ENCODE_OVERFLOW;
                }
            }
            const unsigned int groupCount = static_cast<unsigned int>(record->m_CollisionGroups.size());
            if (!stream.Put(&groupCount, 4u)) return PACKET_ENCODE_OVERFLOW;
            for (std::list<CollisionGroupDesc>::const_iterator group =
                     record->m_CollisionGroups.begin();
                 group != record->m_CollisionGroups.end(); ++group) {
                if (!stream.Put(&group->Id, 2u)) return PACKET_ENCODE_OVERFLOW;
                if (!stream.PutFloat(group->Health)) return PACKET_ENCODE_OVERFLOW;
            }
        }
    }
    if (!stream.Put(&m_SaveFailureCount, 4u)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RS 06bdee6f (and the m_Description twin): append(count, ' '), then the 2*count run is counted
// (06bdeefc only records the error) and copied over the string anyway (06bdef1f). The port
// stops when the run does not fit; the caller returns the stream error.
static bool RPCServerGetWideText(CRPCWireStream& stream, std::wstring& text) {
    unsigned short length = 0;
    if (!stream.Get(&length, 2u)) return false;
    text.append(static_cast<std::wstring::size_type>(length), L' ');
    const unsigned int bytes = static_cast<unsigned int>(length) * 2u;
    if (!stream.Reserve(bytes, PACKET_DECODE_OVERRUN)) return false;
    stream.GetUncounted(&text[0], bytes);
    return true;
}

// RS 06bdf2e6 (+0x274; +0x278 at 06bdf4c1). The new-expression test only skips the zero
// stores; a null block is written through, reproduced on purpose. RC 06b40d6f: the array run is
// checked (not committed) before the allocation, and a null array returns 5 (the RS copy has
// no null test there).
static unsigned int RPCServerGetIDBlock(CRPCWireStream& stream, CDAPacket& packet,
    RPCServerCostumeBlock*& out) {
    unsigned char present = 0;
    if (!stream.Get(&present, 1u)) return packet.m_MarshalError;
    if (present == 0) return 0;
    RPCServerCostumeBlock* block = static_cast<RPCServerCostumeBlock*>(
        ::operator new(sizeof(RPCServerCostumeBlock), std::nothrow));
    if (block != nullptr) {
        block->ids = nullptr;
        block->count = 0;
        block->rightHand = 0;
        block->leftHand = 0;
        block->body = 0;
        block->head = 0;
    }
    out = block;
    if (!stream.Get(&block->body, 4u)) return packet.m_MarshalError;
    if (!stream.Get(&block->head, 4u)) return packet.m_MarshalError;
    if (!stream.Get(&block->leftHand, 4u)) return packet.m_MarshalError;
    if (!stream.Get(&block->rightHand, 4u)) return packet.m_MarshalError;
    if (!stream.Get(&block->count, 4u)) return packet.m_MarshalError;
    // The receivers copy count ids into a block of count << 2 bytes (RS 06bdfe29) and into
    // Costume::AccessoryIds[8] (RS 06bd4a3c, 06bd4ac1), bounded by the count alone. The port
    // fails a count above the eight slots, which also keeps count << 2 from wrapping.
    if (static_cast<unsigned int>(block->count) > RPC_COSTUME_ACCESSORY_SLOTS) {
        packet.m_MarshalError = PACKET_DECODE_OVERRUN;
        return packet.m_MarshalError;
    }
    if (static_cast<unsigned int>(block->count) != 0) {                      // unsigned
        const unsigned int bytes = static_cast<unsigned int>(block->count) << 2;
        // RS allocates before the run is checked (never null-tested) in retail; RC checks the run
        // first. The port tests the room before allocating.
        if (!RPCWireFits(packet, bytes)) packet.m_MarshalError = PACKET_DECODE_OVERRUN;
        if (packet.m_MarshalError != 0) return packet.m_MarshalError;
        block->ids = static_cast<unsigned int*>(::operator new(bytes, std::nothrow));
        if (block->ids == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(block->ids, bytes)) return packet.m_MarshalError;
    }
    return 0;
}

// RS 06bdebe0 / RC 06b40500. A failed read returns at once; retail leaks the record being
// decoded and an equipment record not yet pushed, the port links both first so the packet
// frees them.
unsigned int CDAPCharacterInfo::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    CRPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned char count = 0;
    if (!stream.Get(&count, 1u)) return m_MarshalError;
    // A word counter against the byte count.
    for (unsigned short index = 0; index < static_cast<unsigned short>(count); ++index) {
        // new(0x27c); null skips the whole record.
        CRPCServerCharacterRecord* record = new (std::nothrow) CRPCServerCharacterRecord();
        if (record == nullptr) continue;
        // Retail links the record after its last field and leaks it when one fails; the port
        // links it first, so the packet frees it.
        m_Records.push_back(record);
        unsigned short nameLength = 0;
        if (!stream.Get(&nameLength, 2u)) return m_MarshalError;
        // RC 06b406c0 consumes the length word and then bounds it (0x4a); RS copies the full
        // wire length into the 0x200-byte name with no bound (06bded98..06bdedf0). Both builds
        // bound it here.
        if (nameLength >= 0x200u) return 0x4au;
        if (!stream.Get(record->m_Name.Buffer, nameLength)) return m_MarshalError;
        record->m_Name.Buffer[nameLength] = '\0';
        if (!stream.Get(&record->m_IsRestart, 1u)) return m_MarshalError;
        if (!stream.Get(&record->m_IsAutoSave, 1u)) return m_MarshalError;
        if (!RPCServerGetWideText(stream, record->m_CharacterName)) return m_MarshalError;
        if (!RPCServerGetWideText(stream, record->m_Description)) return m_MarshalError;
        if (!stream.Get(&record->m_DescripStrID, 4u)) return m_MarshalError;
        if (!stream.Get(&record->m_TimestampHigh, 4u)) return m_MarshalError;
        if (!stream.Get(&record->m_TimestampLow, 4u)) return m_MarshalError;
        if (!stream.Get(&record->m_ShipArchetype, 4u)) return m_MarshalError;
        if (!stream.Get(&record->m_Money, 4u)) return m_MarshalError;
        if (!stream.Get(&record->m_SystemID, 4u)) return m_MarshalError;
        if (!stream.Get(&record->m_BaseID, 4u)) return m_MarshalError;
        if (!stream.Get(&record->m_LocationID, 4u)) return m_MarshalError;
        if (!stream.Get(&record->m_VoiceID, 4u)) return m_MarshalError;
        if (!stream.Get(&record->m_Rank, 4u)) return m_MarshalError;
        if (!stream.Get(&record->Field_0x24c, 4u)) return m_MarshalError;
        if (!stream.Get(&record->m_HullStatusBits, 4u)) return m_MarshalError;     // integer move
        if (!stream.Get(&record->m_NumKills, 4u)) return m_MarshalError;
        if (!stream.Get(&record->m_NumMissionFailures, 4u)) return m_MarshalError;
        if (!stream.Get(&record->m_NumMissionSuccesses, 4u)) return m_MarshalError;
        unsigned int error = RPCServerGetIDBlock(stream, *this, record->m_ComCostume);
        if (error != 0) return error;
        error = RPCServerGetIDBlock(stream, *this, record->m_BaseCostume);
        if (error != 0) return error;
        if (!stream.Get(&record->m_EquipmentCount, 1u)) return m_MarshalError;
        // Word counter against the stored byte, re-read each round.
        for (unsigned short item = 0; item < static_cast<unsigned short>(record->m_EquipmentCount);
             ++item) {
            // A null record skips this element's reads.
            RPCServerEquipRecord* equipRecord = static_cast<RPCServerEquipRecord*>(
                ::operator new(sizeof(RPCServerEquipRecord), std::nothrow));
            if (equipRecord == nullptr) continue;
            equipRecord->archID = 0;
            equipRecord->count = 0;
            equipRecord->health = 0.0f;
            equipRecord->id = 0;
            equipRecord->equipped = 0;
            equipRecord->mission = 0;
            equipRecord->hardpointSize = 0;
            equipRecord->hardpoint = nullptr;
            // Linked first (retail links it after its last field and leaks it on a failure).
            record->m_Equipment.PushBack(equipRecord);
            if (!stream.Get(&equipRecord->count, 4u)) return m_MarshalError;
            if (!stream.Get(&equipRecord->health, 4u)) return m_MarshalError;            // integer move
            if (!stream.Get(&equipRecord->archID, 4u)) return m_MarshalError;
            if (!stream.Get(&equipRecord->id, 2u)) return m_MarshalError;
            if (!stream.Get(&equipRecord->equipped, 1u)) return m_MarshalError;
            if (!stream.Get(&equipRecord->mission, 1u)) return m_MarshalError;
            if (!stream.Get(&equipRecord->hardpointSize, 2u)) return m_MarshalError;
            // Retail takes any 16-bit size; the receivers intern the name for the life of the
            // process. The port fails a hardpoint block above RPC_HARDPOINT_MAX_SIZE.
            if (equipRecord->hardpointSize > RPC_HARDPOINT_MAX_SIZE) {
                m_MarshalError = PACKET_DECODE_OVERRUN;
                return m_MarshalError;
            }
            // RC 06b411fc: the run is checked first, a null block returns 5. RS allocates (zero
            // bytes included) before the check in retail and has no null test. The port tests
            // the room before allocating.
            if (!RPCWireFits(*this, equipRecord->hardpointSize)) m_MarshalError = PACKET_DECODE_OVERRUN;
            if (m_MarshalError != 0) return m_MarshalError;
            equipRecord->hardpoint = static_cast<char*>(::operator new(equipRecord->hardpointSize, std::nothrow));
            if (equipRecord->hardpoint == nullptr) return PACKET_NO_MEMORY;
            if (!stream.Get(equipRecord->hardpoint, equipRecord->hardpointSize)) return m_MarshalError;
            // AppendCopy (RS 06bdc94f) and StringAlloc copy a hardpoint to its terminator; retail
            // stores the bytes without looking for one. The port fails a non-empty hardpoint
            // whose last byte is not 0.
            if (equipRecord->hardpointSize != 0 && equipRecord->hardpoint[equipRecord->hardpointSize - 1] != '\0') {
                m_MarshalError = PACKET_DECODE_OVERRUN;
                return m_MarshalError;
            }
        }
        unsigned int groupCount = 0;
        if (!stream.Get(&groupCount, 4u)) return m_MarshalError;
        for (unsigned int group = 0; group < groupCount; ++group) {
            // The node is linked first; its value is the stack pair {count just read, residue}.
            // The low word is then overwritten, so the pad keeps the count's high half. The
            // residue is always overwritten by the Health read or the decode fails, so 0 here is
            // exact.
            CollisionGroupDesc value;
            std::memcpy(&value, &groupCount, 4u);
            value.Health = 0.0f;
            record->m_CollisionGroups.push_back(value);
            CollisionGroupDesc& linked = record->m_CollisionGroups.back();
            if (!stream.Get(&linked.Id, 2u)) return m_MarshalError;
            if (!stream.Get(&linked.Health, 4u)) return m_MarshalError;        // integer move
        }
    }
    if (!stream.Get(&m_SaveFailureCount, 4u)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// RS 06bdea20 / RC 06b40340.
void CDAPCharacterInfo::Dump(std::ostream& out) const {
    if (m_Records.size() != 0) {
        out << "   Num Characters : " << static_cast<unsigned int>(m_Records.size()) << "\n";
    }
}

// ===== end SERVER 0x01..0x1f part 2 =====
