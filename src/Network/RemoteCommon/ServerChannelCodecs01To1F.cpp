// The wire codecs of the server packet types 0x01..0x1f, CHARACTERINFO last. Compiled into
// both RemoteClient.dll and RemoteServer.dll. Declared in ServerChannelCodecs01To1F.h.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "ServerChannelCodecs.h"
#include "ServerChannelCodecs01To1F.h"
#include "Common/EquipDesc.h"
#include "Port/BitCast.h"
#include <cstring>
#include <new>
#include <string>

// ===== SERVER 0x01..0x1f =====
// Bodies compiled into both DLLs: each RC/RS pair below differs only in addresses.

void CConnectResponsePacket::Dump(std::ostream& out) const {
    out << "   Client ID: " << m_Value << "\n";
}

void CLoginResponsePacket::Dump(std::ostream& out) const {
    // Retail selects the unsigned-character inserter, not a decimal integer.
    out << "   Result   : " << m_Value << "\n";
}

// RC 06b3e780 / RS 06bdb450 (= rpclocal 06d90480). The count is the low word of the list's
// size. Retail loads all three entry fields before writing (the error exit pops the unused
// float); PutFloat loads after the check instead, with the same bytes and error paths.
unsigned int CDAPDamageSpaceObj::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Damage.m_Destroyed, 1)) return PACKET_ENCODE_OVERFLOW;             // raw byte
    if (!stream.Put(&m_Damage.m_Cause, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Damage.m_InflictorID, 4)) return PACKET_ENCODE_OVERFLOW;
    const unsigned short count = (unsigned short)m_Damage.m_Entries.size();
    if (!stream.Put(&count, 2)) return PACKET_ENCODE_OVERFLOW;
    for (std::list<DamageEntry>::const_iterator it = m_Damage.m_Entries.begin();
         it != m_Damage.m_Entries.end(); ++it) {
        if (!stream.Put(&it->m_SubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char fate = (unsigned char)(
            (unsigned int)it->m_Fate & 0xff);
        if (!stream.Put(&fate, 1)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutFloat(it->m_HitPts)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b3e9c0 / RS 06bdb690 (= rpclocal 06d906c0). The decoder APPENDS to the list the ctor
// built; the count is only the (unsigned) loop bound. Each entry is read into a temporary (Fate
// byte zero-extended, float through x87) and only then linked in. The byte at +0x30 is stored
// raw, reproduced on purpose.
unsigned int CDAPDamageSpaceObj::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
    if (!stream.Get(&m_Damage.m_Destroyed, 1)) return m_MarshalError;
    if (!stream.Get(&m_Damage.m_Cause, 4)) return m_MarshalError;
    if (!stream.Get(&m_Damage.m_InflictorID, 4)) return m_MarshalError;
    unsigned short count = 0;
    if (!stream.Get(&count, 2)) return m_MarshalError;
    for (unsigned int index = 0; index < (unsigned int)count; ++index) {
        // Retail seeds the temporary with SUBOBJ_ID_NONE, -1.0f, 0; every field is overwritten
        // below.
        DamageEntry entry;
        if (!stream.Get(&entry.m_SubObjID, 2)) return m_MarshalError;
        unsigned char fate = 0;
        if (!stream.Get(&fate, 1)) return m_MarshalError;
        if (!stream.Reserve(4, PACKET_DECODE_OVERRUN)) return m_MarshalError;
        entry.m_HitPts = *reinterpret_cast<const float*>(m_MarshalPtr);
        stream.CommitReadPointer(4);
        entry.m_Fate = (DamageEntry::SubObjFate)(unsigned int)fate;
        m_Damage.m_Entries.push_back(entry);
        ++m_Damage.m_Count;
    }
    return stream.Finish(outLength, false);
}

// RC 06b5cf10 / RS 06bf03e0.
unsigned int CServerDestroyObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_DestroyType, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5d030 / RS 06bf0500.
unsigned int CServerDestroyObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
    if (!stream.Get(&m_DestroyType, 1)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// RC 06b4b2e0 / RS 06be5e00.
CServerLaunchPacket::CServerLaunchPacket() : CDAPacket(FLPACKET_SERVER_LAUNCH) {
    m_Position = {0.0f, 0.0f, 0.0f};
    m_Orientation.w = 1.0f;
    m_Orientation.x = 0.0f;
    m_Orientation.y = 0.0f;
    m_Orientation.z = 0.0f;
}

// RC 06b5e770 / RS 06bf2fc0. m_Position and m_Orientation are each one reservation followed by
// an integer dword copy (06b3a160 / 06b39ec0).
unsigned int CServerLaunchPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ShipID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_LaunchObjID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_LaunchPosIndex, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Position, 12)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Orientation, 16)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5e970 / RS 06bf31c0.
unsigned int CServerLaunchPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ShipID, 4)) return m_MarshalError;
    if (!stream.Get(&m_LaunchObjID, 4)) return m_MarshalError;
    if (!stream.Get(&m_LaunchPosIndex, 4)) return m_MarshalError;
    if (!stream.Get(&m_Position, 12)) return m_MarshalError;
    if (!stream.Get(&m_Orientation, 16)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// RC 06b5eb10 / RS 06bf3360: prints m_Position only.
void CServerLaunchPacket::Dump(std::ostream& out) const {
    out << "   X: " << m_Position.x << "\n";
    out << "   Y: " << m_Position.y << "\n";
    out << "   Z: " << m_Position.z << "\n";
}

// RC 06b5fed0 / RS 06bf4aa0. Retail moves the double through the x87 stack after its 8-byte
// reservation. The destination is cached before the store and the pointer committed after it.
unsigned int CServerCharSelectVerifiedPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_RepInstance, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Reserve(8, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    const unsigned int cached = m_MarshalPtr;
    *reinterpret_cast<double*>(cached) = m_Time;
    m_MarshalPtr = cached + 8;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5fff0 / RS 06bf4bc0: the double is read back as two integer dwords.
unsigned int CServerCharSelectVerifiedPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_RepInstance, 4)) return m_MarshalError;
    if (!stream.Get(&m_Time, 8)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// RC 06b60100 / RS 06bf4cd0.
void CServerCharSelectVerifiedPacket::Dump(std::ostream& out) const {
    out << "   RepInstance: " << m_RepInstance << " time: " << m_Time << "\n";
}

// RC 06b5cc60 / RS 06bf0130.
unsigned int CServerActivateObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Activate, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ActivateParam, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5cdb0 / RS 06bf0280.
unsigned int CServerActivateObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
    if (!stream.Get(&m_Activate, 1)) return m_MarshalError;
    if (!stream.Get(&m_ActivateParam, 4)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// 0x04 CREATESHIP. RS addresses; the RC bodies are identical except the decoder's null test.

// RS 06be5340 (the block's members are built by RPCServerCreateObjectFields).
CServerCreateShipPacket::CServerCreateShipPacket()
    : CDAPacket(FLPACKET_SERVER_CREATESHIP), m_UsingTradelane(0), m_Throttle(0.0f), m_OwnerPlayer(0),
      m_GroupNameID(0), m_ReputationRank(0), m_GroupID(0), m_NameASize(0), m_NameA(nullptr),
      m_NameBSize(0), m_NameB(nullptr), m_DisplayNameLength(0), m_DisplayName(nullptr),
      m_Affiliation(0), m_Attitude(0.0f), m_MarkedBy(0) {
    m_Velocity = {0.0f, 0.0f, 0.0f};
    m_AngularVelocity = {0.0f, 0.0f, 0.0f};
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    // The return is discarded; the sticky error stops the next field.
    EncodeCreateObject(stream, m_Object);
    unsigned char flags = 0;
    if (m_UsingTradelane != 0) flags = CREATE_SHIP_FLAG_USING_TRADELANE;
    if (m_OwnerPlayer != 0) flags |= CREATE_SHIP_FLAG_OWNER_PLAYER;                                        // dword test
    if (m_MarkedBy != 0) flags |= CREATE_SHIP_FLAG_MARKED_BY;
    if (!stream.Put(&flags, 1)) return PACKET_ENCODE_OVERFLOW;
    // One 12-byte check, then an integer copy (06bda4c0).
    if (!stream.Put(&m_Velocity, 12)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char throttleByte = RPCServerQuantize127(&m_Throttle);
    if (!stream.Put(&throttleByte, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_GroupNameID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ReputationRank, 1)) return PACKET_ENCODE_OVERFLOW;
    if ((flags & CREATE_SHIP_FLAG_OWNER_PLAYER) != 0) {
        const unsigned char owner = (unsigned char)(m_OwnerPlayer & 0xff);
        if (!stream.Put(&owner, 1)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_GroupID, 2)) return PACKET_ENCODE_OVERFLOW;
        if (!SinglePlayer()) {
            // The low byte of the length, then 2 * length bytes.
            const unsigned char length =
                (unsigned char)((unsigned int)m_DisplayNameLength & 0xff);
            if (!stream.Put(&length, 1)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.PutBlock(m_DisplayName,
                    (unsigned int)m_DisplayNameLength << 1))
                return PACKET_ENCODE_OVERFLOW;
        }
    } else if (!SinglePlayer()) {
        if (!stream.Put(&m_NameASize, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(m_NameA, m_NameASize)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_NameBSize, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(m_NameB, m_NameBSize)) return PACKET_ENCODE_OVERFLOW;
    }
    if (!SinglePlayer()) {
        if (!stream.Put(&m_Affiliation, 4)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char attitudeByte = RPCServerQuantize127(&m_Attitude);
        if (!stream.Put(&attitudeByte, 1)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RS 06bf12d0 / RC 06b3fee0. Returns the stream error, or 5 when the display name allocation
// fails (the RS copy has no null test).
unsigned int CServerCreateShipPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // The return is discarded; the sticky error stops the next field.
    DecodeCreateObject(stream, m_Object);
    unsigned char flags = 0;
    if (!stream.Get(&flags, 1)) return m_MarshalError;
    // The bits only ever SET the bytes.
    if ((flags & CREATE_SHIP_FLAG_USING_TRADELANE) != 0) m_UsingTradelane = 1;
    if ((flags & CREATE_SHIP_FLAG_MARKED_BY) != 0) m_MarkedBy = 1;
    // One 12-byte check, then an integer copy (06bda4c0).
    if (!stream.Get(&m_Velocity, 12)) return m_MarshalError;
    unsigned char throttleByte = 0;
    if (!stream.Get(&throttleByte, 1)) return m_MarshalError;
    RPCServerExpand127(throttleByte, &m_Throttle);
    if (!stream.Get(&m_GroupNameID, 2)) return m_MarshalError;
    if (!stream.Get(&m_ReputationRank, 1)) return m_MarshalError;
    if ((flags & CREATE_SHIP_FLAG_OWNER_PLAYER) != 0) {
        unsigned char owner = 0;
        if (!stream.Get(&owner, 1)) return m_MarshalError;
        m_OwnerPlayer = (unsigned int)owner;
        if (!stream.Get(&m_GroupID, 2)) return m_MarshalError;
        if (!SinglePlayer()) {
            unsigned char length = 0;
            if (!stream.Get(&length, 1)) return m_MarshalError;
            // Sign-extended (06bf14e1): a length byte of 0x80 or more is negative.
            m_DisplayNameLength = (int)(signed char)length;
            const unsigned int bytes = (unsigned int)m_DisplayNameLength << 1;
            // RC 06b400fb: the run is checked first (not committed); a failed allocation
            // returns 5. RS allocates before the check in retail. The port tests the room
            // before allocating (a length byte of 0x80 or more gives a size of 0xFFFFFF00 or
            // more and fails).
            if (!RPCWireFits(*this, bytes)) m_MarshalError = PACKET_DECODE_OVERRUN;
            if (m_MarshalError != 0) return m_MarshalError;
            m_DisplayName = static_cast<wchar_t*>(::operator new(bytes + 2, std::nothrow));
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
        if (!stream.Get(&m_Affiliation, 4)) return m_MarshalError;
        unsigned char attitudeByte = 0;
        if (!stream.Get(&attitudeByte, 1)) return m_MarshalError;
        RPCServerExpand127(attitudeByte, &m_Attitude);
    }
    return stream.Finish(outLength, false);
}

// ===== end SERVER 0x01..0x1f =====

// ===== SERVER 0x01..0x1f part 2 =====
// 0x03 CHARACTERINFO. RC and RS bodies are identical except the decoder's room checks and
// null tests (RC only, followed by the port). Addresses are RS unless marked.

// RS 06bd4ed0.
void RPCServerCostumeBlockFree(RPCServerCostumeBlock* block) {
    if (block->ids != nullptr) ::operator delete(block->ids);
    ::operator delete(block);
}

RPCServerCharacterRecord::RPCServerCharacterRecord()
    : isRestart(0), isAutoSave(0), descripStrID(0), timestampLow(0), timestampHigh(0),
      shipArchetype(0), money(0), systemID(0), baseID(0), locationID(0),
      voiceID(0), rank(0), Field_0x24c(0), hullStatusBits(0), numKills(0),
      numMissionFailures(0), numMissionSuccesses(0), equipmentCount(0), comCostume(nullptr), baseCostume(nullptr) {
    name.m_Buffer[0] = '\0';
}

// 06bdeab2: +0x274, then +0x278; the members follow in reverse declaration order.
RPCServerCharacterRecord::~RPCServerCharacterRecord() {
    if (comCostume != nullptr) RPCServerCostumeBlockFree(comCostume);
    if (baseCostume != nullptr) RPCServerCostumeBlockFree(baseCostume);
}

// 06bdea60.
CDAPCharacterInfo::~CDAPCharacterInfo() {
    for (std::list<RPCServerCharacterRecord*>::iterator it = m_Records.begin();
         it != m_Records.end(); ++it) {
        if (*it != nullptr) delete *it;
    }
}

// CHARACTERINFO id block from an inline Costume (RC 06b355f8, used for record +0x274 <- src+0x274
// and +0x278 <- src+0x2a8). The new-expression test only skips the zero stores (a null block is
// written through, reproduced on purpose); part ids in the order [1],[0],[2],[3]; the accessory
// copy is not bounded by the eight slots.
RPCServerCostumeBlock* RPCServerCostumeBlock::FromCostume(const Costume& source) {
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
    block->body = source.m_PartIDs[1];
    block->head = source.m_PartIDs[0];
    block->leftHand = source.m_PartIDs[2];
    block->rightHand = source.m_PartIDs[3];
    block->count = (int)source.m_AccessoryCount;
    if ((unsigned int)block->count == 0)
        return block;
    block->ids = static_cast<unsigned int*>(
        ::operator new((unsigned int)block->count << 2, std::nothrow));
    const unsigned int* sourceIDs = &source.m_AccessoryIDs[0];
    for (unsigned int index = 0; index < (unsigned int)block->count; ++index) {
        block->ids[index] = sourceIDs[index];
    }
    return block;
}

// RS 06bdfdae (+0x274; +0x278 likewise): the new-expression test only skips the zero stores
// (a null block is written through, reproduced on purpose); the copy is bounded by the
// DESTINATION's count; the decoder admits at most eight ids.
void RPCServerCostumeBlock::Copy(RPCServerCostumeBlock** out,
    const RPCServerCostumeBlock* source) {
    if (source == nullptr) return;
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
    *out = block;
    block->body = source->body;
    block->head = source->head;
    block->rightHand = source->rightHand;
    block->leftHand = source->leftHand;
    block->count = source->count;
    if ((unsigned int)block->count == 0)
        return;
    block->ids = static_cast<unsigned int*>(
        ::operator new((unsigned int)block->count << 2, std::nothrow));
    for (unsigned int index = 0; index < (unsigned int)block->count; ++index) {
        block->ids[index] = source->ids[index];
    }
}

// One wire record from one CharacterSet::CharacterInfo (RC 06b353cf). Retail builds it twice:
// hop 1 here into a stack list, hop 2 (RC 06b42690, = rpclocal 06d955c0) deep-copies every
// non-null value into the packet and derives +0x260 from the equipment list's size. Every hop
// re-allocates, so one hop plus that postscript yields the same record.
void RPCServerCharacterRecord::FillFromInfo(const CharacterSet::CharacterInfo* source) {
    name = source->id;
    isRestart = source->isRestart;                     // raw byte
    isAutoSave = source->isAutoSave;                    // raw byte
    characterName = source->name;
    description = source->description;
    descripStrID = source->descripStrID;
    timestampLow = source->timestampLow;
    timestampHigh = source->timestampHigh;
    shipArchetype = source->shipArchetype;
    money = (unsigned int)source->money;
    systemID = source->systemID;                       // <- +0x260
    voiceID = source->voiceID;                        // <- +0x26c
    rank = source->rank;                           // <- +0x270
    baseID = source->baseID;                         // <- +0x264
    locationID = source->locationID;                     // <- +0x268
    hullStatusBits = BitCast<unsigned int>(source->hullStatus);   // integer move
    numKills = (unsigned int)source->numKills;             // <- +0x238
    numMissionFailures = (unsigned int)source->numMissionFailures;   // <- +0x240
    numMissionSuccesses = (unsigned int)source->numMissionSuccesses;  // <- +0x23c
    comCostume = RPCServerCostumeBlock::FromCostume(source->comCostume);
    baseCostume = RPCServerCostumeBlock::FromCostume(source->baseCostume);
    // One 0x18 record per EquipDesc, no filter.
    for (std::list<EquipDesc>::const_iterator it = source->equipment.m_Items.begin();
         it != source->equipment.m_Items.end(); ++it) {
        // The new-expression test only skips the zero stores; a null record is written
        // through, reproduced on purpose.
        RPCEquipWireRecord* e = static_cast<RPCEquipWireRecord*>(
            ::operator new(sizeof(RPCEquipWireRecord), std::nothrow));
        if (e != nullptr) {
            e->archID = 0;
            e->count = 0;
            e->health = 0.0f;
            e->id = 0;
            e->hardpointSize = 0;
            e->hardpoint = nullptr;
            e->equipped = 0;
            e->mission = 0;
        }
        e->archID = it->m_ArchID;
        e->count = it->m_Count;
        e->health = it->m_Health;
        e->id = it->m_ID;
        e->equipped = it->m_Equipped;                             // raw byte
        // EquipDesc +0x18 (bMission) copied as a raw byte.
        e->mission = it->m_Mission;
        // Bare new(strlen + 1); the size is stored truncated to a word.
        const unsigned int length = (unsigned int)std::strlen(it->m_Hardpoint) + 1;
        e->hardpoint = static_cast<char*>(::operator new(length, std::nothrow));
        const char* text = it->m_Hardpoint;
        char* out = e->hardpoint;
        char value;
        do {
            value = *text++;
            *out++ = value;
        } while (value != '\0');
        e->hardpointSize = (unsigned short)length;
        equipment.PushBack(e);
    }
    // Hop 2's postscript: +0x260 = low byte of the equipment list size, or 0.
    equipmentCount = (equipment.m_Records != nullptr)
        ? (unsigned char)(equipment.m_Records->size() & 0xff) : 0u;
    // From src+0x254.
    collisionGroups = source->collisionGroups;
}

// HandleCharacterInfo 06bd48e7: one CharacterSet::CharacterInfo from one wire record (the
// inverse of the sender's permutation).
void RPCServerCharacterRecord::FillInfo(CharacterSet::CharacterInfo* dest) const {
    dest->id = name;
    dest->isRestart = (isRestart != 0) ? 1u : 0u;
    dest->isAutoSave = (isAutoSave != 0) ? 1u : 0u;
    dest->name = characterName;
    dest->description = description;
    dest->descripStrID = descripStrID;
    dest->timestampLow = timestampLow;
    dest->timestampHigh = timestampHigh;
    dest->shipArchetype = shipArchetype;
    dest->money = (int)money;
    dest->voiceID = voiceID;                                    // -> +0x26c
    dest->rank = rank;                                       // -> +0x270
    dest->baseID = baseID;                                     // -> +0x264
    dest->locationID = locationID;                                 // -> +0x268
    dest->systemID = systemID;                                   // -> +0x260
    std::memcpy(&dest->hullStatus, &hullStatusBits, sizeof(dest->hullStatus));               // -> +0x244
    dest->numKills = (int)numKills;                 // -> +0x238
    dest->numMissionFailures = (int)numMissionFailures;       // -> +0x240
    dest->numMissionSuccesses = (int)numMissionSuccesses;      // -> +0x23c
    // A null block leaves the Costume as constructed; otherwise [1],[0],[3],[2], the count,
    // and an unsigned copy bounded by the count alone in retail; the decoder admits at most
    // eight; the bound re-read from the block every round.
    const RPCServerCostumeBlock* blocks[2] = { comCostume, baseCostume };
    Costume* costumes[2] = { &dest->comCostume, &dest->baseCostume };
    for (int which = 0; which < 2; ++which) {
        const RPCServerCostumeBlock* block = blocks[which];
        if (block == nullptr) continue;
        Costume& out = *costumes[which];
        out.m_PartIDs[1] = block->body;
        out.m_PartIDs[0] = block->head;
        out.m_PartIDs[3] = block->rightHand;
        out.m_PartIDs[2] = block->leftHand;
        out.m_AccessoryCount = (unsigned int)block->count;
        unsigned int* outIDs = &out.m_AccessoryIDs[0];
        for (unsigned int index = 0; index < (unsigned int)block->count; ++index) {
            outIDs[index] = block->ids[index];
        }
    }
    // Only the handle's list header is tested. Each element is a default EquipDesc appended to
    // +0x248, then the setters on the appended node.
    if (equipment.m_Records != nullptr) {
        for (std::list<RPCEquipWireRecord*>::const_iterator it =
                 equipment.m_Records->begin();
             it != equipment.m_Records->end(); ++it) {
            const RPCEquipWireRecord* e = *it;
            dest->equipment.m_Items.push_back(EquipDesc());
            EquipDesc& item = dest->equipment.m_Items.back();
            item.SetArchID(e->archID);
            item.SetCount(e->count);
            item.SetID(e->id);
            item.SetEquipped(e->equipped);                                // raw byte
            item.SetStatus(e->health);
            // The wire byte stored raw into EquipDesc +0x18.
            std::memcpy(&item.m_Mission, &e->mission, sizeof(item.m_Mission));
            CacheString hardpoint;
            hardpoint.m_Value = StringAlloc(e->hardpoint, false);
            item.SetHardpoint(hardpoint);
        }
    }
    // Onto +0x254.
    dest->collisionGroups = collisionGroups;
}

// RS 06bdfb70 (packet method, = rpclocal 06d94460). The new-expression test only skips the
// ctor; the copy runs on the result either way (reproduced on purpose).
void CDAPCharacterInfo::CopyRecordsTo(std::list<RPCServerCharacterRecord*>& dest) const {
    for (std::list<RPCServerCharacterRecord*>::const_iterator it = m_Records.begin();
         it != m_Records.end(); ++it) {
        const RPCServerCharacterRecord* from = *it;
        if (from == nullptr) continue;
        RPCServerCharacterRecord* to = new (std::nothrow) RPCServerCharacterRecord();
        to->name = from->name;
        to->isRestart = from->isRestart;
        to->isAutoSave = from->isAutoSave;
        to->characterName = from->characterName;
        to->description = from->description;
        to->descripStrID = from->descripStrID;
        to->timestampLow = from->timestampLow;
        to->timestampHigh = from->timestampHigh;
        to->shipArchetype = from->shipArchetype;
        to->money = from->money;
        to->systemID = from->systemID;
        to->baseID = from->baseID;
        to->locationID = from->locationID;
        to->voiceID = from->voiceID;
        to->rank = from->rank;
        to->Field_0x24c = from->Field_0x24c;
        to->hullStatusBits = from->hullStatusBits;
        to->numKills = from->numKills;
        to->numMissionFailures = from->numMissionFailures;
        to->numMissionSuccesses = from->numMissionSuccesses;
        RPCServerCostumeBlock::Copy(&to->comCostume, from->comCostume);
        RPCServerCostumeBlock::Copy(&to->baseCostume, from->baseCostume);
        to->equipment.AppendCopy(from->equipment);
        // +0x260 = low byte of the copied list's size, or 0.
        to->equipmentCount = (to->equipment.m_Records != nullptr)
            ? (unsigned char)(to->equipment.m_Records->size() & 0xff) : 0u;
        to->collisionGroups = from->collisionGroups;
        dest.push_back(to);
    }
}

// Helpers local to this file.
namespace
{
    // RS 06be0281 (characterName) / 06be02fb (m_Description): the length word in characters is checked; the
    // 2*length run is counted (the overflow error is recorded) but NOT tested before the copy, so
    // an oversized string is written past the buffer and the next field fails. Reproduced on
    // purpose.
    bool RPCServerPutWideText(RPCWireStream& stream, const std::wstring& text) {
        const unsigned short length = (unsigned short)(text.size() & 0xffff);
        if (!stream.Put(&length, 2)) return false;
        const unsigned int bytes = (unsigned int)length * 2;
        stream.Reserve(bytes, PACKET_ENCODE_OVERFLOW);
        stream.PutReserved(text.c_str(), bytes);
        return true;
    }

    // RS 06be0636 (+0x274) and 06be07d6 (+0x278).
    bool RPCServerPutIDBlock(RPCWireStream& stream, const RPCServerCostumeBlock* block) {
        const unsigned char present = (block != nullptr) ? 1u : 0u;
        if (!stream.Put(&present, 1)) return false;
        if (block == nullptr) return true;
        if (!stream.Put(&block->body, 4)) return false;
        if (!stream.Put(&block->head, 4)) return false;
        if (!stream.Put(&block->leftHand, 4)) return false;
        if (!stream.Put(&block->rightHand, 4)) return false;
        if (!stream.Put(&block->count, 4)) return false;
        // count dwords as one count*4 byte block, checked before the copy.
        return stream.PutBlock(block->ids, (unsigned int)block->count << 2);
    }
} // namespace

// RS 06be00e0 / RC 06b41aa0.
unsigned int CDAPCharacterInfo::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    // The low byte of the list size.
    const unsigned char count = (unsigned char)(m_Records.size() & 0xff);
    if (!stream.Put(&count, 1)) return PACKET_ENCODE_OVERFLOW;
    // A zero count skips the walk; otherwise the whole ring is walked.
    if (count != 0) {
        for (std::list<RPCServerCharacterRecord*>::const_iterator it = m_Records.begin();
             it != m_Records.end(); ++it) {
            const RPCServerCharacterRecord* record = *it;
            if (record == nullptr) continue;
            // An unbounded strlen, truncated to a word.
            const unsigned short nameLength =
                (unsigned short)std::strlen(record->name.m_Buffer);
            if (!stream.Put(&nameLength, 2)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.PutBlock(record->name.m_Buffer, nameLength)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->isRestart, 1)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->isAutoSave, 1)) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutWideText(stream, record->characterName)) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutWideText(stream, record->description)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->descripStrID, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->timestampHigh, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->timestampLow, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->shipArchetype, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->money, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->systemID, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->baseID, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->locationID, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->voiceID, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->rank, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->Field_0x24c, 4)) return PACKET_ENCODE_OVERFLOW;
            // The hull status crosses the x87 stack.
            if (!stream.PutFloat(*reinterpret_cast<const float*>(&record->hullStatusBits)))
                return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->numKills, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->numMissionFailures, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->numMissionSuccesses, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutIDBlock(stream, record->comCostume)) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutIDBlock(stream, record->baseCostume)) return PACKET_ENCODE_OVERFLOW;
            // The stored count byte, then the whole list.
            if (!stream.Put(&record->equipmentCount, 1)) return PACKET_ENCODE_OVERFLOW;
            if (record->equipment.m_Records != nullptr) {
                for (std::list<RPCEquipWireRecord*>::const_iterator item =
                         record->equipment.m_Records->begin();
                     item != record->equipment.m_Records->end(); ++item) {
                    const RPCEquipWireRecord* equipRecord = *item;
                    if (!stream.Put(&equipRecord->count, 4)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.PutFloat(equipRecord->health)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->archID, 4)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->id, 2)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->equipped, 1)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->mission, 1)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->hardpointSize, 2)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.PutBlock(equipRecord->hardpoint, equipRecord->hardpointSize))
                        return PACKET_ENCODE_OVERFLOW;
                }
            }
            const unsigned int groupCount = (unsigned int)record->collisionGroups.size();
            if (!stream.Put(&groupCount, 4)) return PACKET_ENCODE_OVERFLOW;
            for (std::list<CollisionGroupDesc>::const_iterator group =
                     record->collisionGroups.begin();
                 group != record->collisionGroups.end(); ++group) {
                if (!stream.Put(&group->id, 2)) return PACKET_ENCODE_OVERFLOW;
                if (!stream.PutFloat(group->health)) return PACKET_ENCODE_OVERFLOW;
            }
        }
    }
    if (!stream.Put(&m_SaveFailureCount, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Helpers local to this file.
namespace
{
    // RS 06bdee6f (and the m_Description twin): append(count, ' '), then the 2*count run is counted
    // (06bdeefc only records the error) and copied over the string anyway (06bdef1f). The port
    // stops when the run does not fit; the caller returns the stream error.
    bool RPCServerGetWideText(RPCWireStream& stream, std::wstring& text) {
        unsigned short length = 0;
        if (!stream.Get(&length, 2)) return false;
        text.append((std::wstring::size_type)length, L' ');
        const unsigned int bytes = (unsigned int)length * 2;
        if (!stream.Reserve(bytes, PACKET_DECODE_OVERRUN)) return false;
        stream.GetUncounted(&text[0], bytes);
        return true;
    }

    // RS 06bdf2e6 (+0x274; +0x278 at 06bdf4c1). The new-expression test only skips the zero
    // stores; a null block is written through, reproduced on purpose. RC 06b40d6f: the array run is
    // checked (not committed) before the allocation, and a null array returns 5 (the RS copy has
    // no null test there).
    unsigned int RPCServerGetIDBlock(RPCWireStream& stream, CDAPacket& packet,
        RPCServerCostumeBlock*& out) {
        unsigned char present = 0;
        if (!stream.Get(&present, 1)) return packet.m_MarshalError;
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
        if (!stream.Get(&block->body, 4)) return packet.m_MarshalError;
        if (!stream.Get(&block->head, 4)) return packet.m_MarshalError;
        if (!stream.Get(&block->leftHand, 4)) return packet.m_MarshalError;
        if (!stream.Get(&block->rightHand, 4)) return packet.m_MarshalError;
        if (!stream.Get(&block->count, 4)) return packet.m_MarshalError;
        // The receivers copy count ids into a block of count << 2 bytes (RS 06bdfe29) and into
        // Costume::m_AccessoryIDs[8] (RS 06bd4a3c, 06bd4ac1), bounded by the count alone. The port
        // fails a count above the eight slots, which also keeps count << 2 from wrapping.
        if ((unsigned int)block->count > RPC_COSTUME_ACCESSORY_SLOTS) {
            packet.m_MarshalError = PACKET_DECODE_OVERRUN;
            return packet.m_MarshalError;
        }
        if ((unsigned int)block->count != 0) {                      // unsigned
            const unsigned int bytes = (unsigned int)block->count << 2;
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
} // namespace

// RS 06bdebe0 / RC 06b40500. A failed read returns at once; retail leaks the record being
// decoded and an equipment record not yet pushed, the port links both first so the packet
// frees them.
unsigned int CDAPCharacterInfo::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned char count = 0;
    if (!stream.Get(&count, 1)) return m_MarshalError;
    // A word counter against the byte count.
    for (unsigned short index = 0; index < (unsigned short)count; ++index) {
        // new(0x27c); null skips the whole record.
        RPCServerCharacterRecord* record = new (std::nothrow) RPCServerCharacterRecord();
        if (record == nullptr) continue;
        // Retail links the record after its last field and leaks it when one fails; the port
        // links it first, so the packet frees it.
        m_Records.push_back(record);
        unsigned short nameLength = 0;
        if (!stream.Get(&nameLength, 2)) return m_MarshalError;
        // RC 06b406c0 consumes the length word and then bounds it (0x4a); RS copies the full
        // wire length into the 0x200-byte name with no bound (06bded98..06bdedf0). Both builds
        // bound it here.
        if (nameLength >= 0x200u) return 0x4a;
        if (!stream.Get(record->name.m_Buffer, nameLength)) return m_MarshalError;
        record->name.m_Buffer[nameLength] = '\0';
        if (!stream.Get(&record->isRestart, 1)) return m_MarshalError;
        if (!stream.Get(&record->isAutoSave, 1)) return m_MarshalError;
        if (!RPCServerGetWideText(stream, record->characterName)) return m_MarshalError;
        if (!RPCServerGetWideText(stream, record->description)) return m_MarshalError;
        if (!stream.Get(&record->descripStrID, 4)) return m_MarshalError;
        if (!stream.Get(&record->timestampHigh, 4)) return m_MarshalError;
        if (!stream.Get(&record->timestampLow, 4)) return m_MarshalError;
        if (!stream.Get(&record->shipArchetype, 4)) return m_MarshalError;
        if (!stream.Get(&record->money, 4)) return m_MarshalError;
        if (!stream.Get(&record->systemID, 4)) return m_MarshalError;
        if (!stream.Get(&record->baseID, 4)) return m_MarshalError;
        if (!stream.Get(&record->locationID, 4)) return m_MarshalError;
        if (!stream.Get(&record->voiceID, 4)) return m_MarshalError;
        if (!stream.Get(&record->rank, 4)) return m_MarshalError;
        if (!stream.Get(&record->Field_0x24c, 4)) return m_MarshalError;
        if (!stream.Get(&record->hullStatusBits, 4)) return m_MarshalError;     // integer move
        if (!stream.Get(&record->numKills, 4)) return m_MarshalError;
        if (!stream.Get(&record->numMissionFailures, 4)) return m_MarshalError;
        if (!stream.Get(&record->numMissionSuccesses, 4)) return m_MarshalError;
        unsigned int error = RPCServerGetIDBlock(stream, *this, record->comCostume);
        if (error != 0) return error;
        error = RPCServerGetIDBlock(stream, *this, record->baseCostume);
        if (error != 0) return error;
        if (!stream.Get(&record->equipmentCount, 1)) return m_MarshalError;
        // Word counter against the stored byte, re-read each round.
        for (unsigned short item = 0; item < (unsigned short)record->equipmentCount;
             ++item) {
            // A null record skips this element's reads.
            RPCEquipWireRecord* equipRecord = static_cast<RPCEquipWireRecord*>(
                ::operator new(sizeof(RPCEquipWireRecord), std::nothrow));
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
            record->equipment.PushBack(equipRecord);
            if (!stream.Get(&equipRecord->count, 4)) return m_MarshalError;
            if (!stream.Get(&equipRecord->health, 4)) return m_MarshalError;            // integer move
            if (!stream.Get(&equipRecord->archID, 4)) return m_MarshalError;
            if (!stream.Get(&equipRecord->id, 2)) return m_MarshalError;
            if (!stream.Get(&equipRecord->equipped, 1)) return m_MarshalError;
            if (!stream.Get(&equipRecord->mission, 1)) return m_MarshalError;
            if (!stream.Get(&equipRecord->hardpointSize, 2)) return m_MarshalError;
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
        if (!stream.Get(&groupCount, 4)) return m_MarshalError;
        for (unsigned int group = 0; group < groupCount; ++group) {
            // The node is linked first; its value is the stack pair {count just read, residue}.
            // The low word is then overwritten, so the pad keeps the count's high half. The
            // residue is always overwritten by the Health read or the decode fails, so 0 here is
            // exact.
            CollisionGroupDesc value;
            std::memcpy(&value, &groupCount, sizeof(groupCount));
            value.health = 0.0f;
            record->collisionGroups.push_back(value);
            CollisionGroupDesc& linked = record->collisionGroups.back();
            if (!stream.Get(&linked.id, 2)) return m_MarshalError;
            if (!stream.Get(&linked.health, 4)) return m_MarshalError;        // integer move
        }
    }
    if (!stream.Get(&m_SaveFailureCount, 4)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// RS 06bdea20 / RC 06b40340.
void CDAPCharacterInfo::Dump(std::ostream& out) const {
    if (m_Records.size() != 0) {
        out << "   Num Characters : " << (unsigned int)m_Records.size() << "\n";
    }
}

// ===== end SERVER 0x01..0x1f part 2 =====
