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
    out << "   Client ID: " << Value << "\n";
}

void CLoginResponsePacket::Dump(std::ostream& out) const {
    // Retail selects the unsigned-character inserter, not a decimal integer.
    out << "   Result   : " << Value << "\n";
}

// RC 06b3e780 / RS 06bdb450 (= rpclocal 06d90480). The count is the low word of the list's
// size. Retail loads all three entry fields before writing (the error exit pops the unused
// float); PutFloat loads after the check instead, with the same bytes and error paths.
unsigned int CDAPDamageSpaceObj::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Damage.Destroyed, 1)) return PACKET_ENCODE_OVERFLOW;             // raw byte
    if (!stream.Put(&Damage.Cause, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Damage.InflictorID, 4)) return PACKET_ENCODE_OVERFLOW;
    const unsigned short count = (unsigned short)Damage.Entries.size();
    if (!stream.Put(&count, 2)) return PACKET_ENCODE_OVERFLOW;
    for (std::list<DamageEntry>::const_iterator it = Damage.Entries.begin();
         it != Damage.Entries.end(); ++it) {
        if (!stream.Put(&it->SubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char fate = (unsigned char)(
            (unsigned int)it->Fate & 0xff);
        if (!stream.Put(&fate, 1)) return PACKET_ENCODE_OVERFLOW;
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
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, 4)) return MarshalError;
    if (!stream.Get(&Damage.Destroyed, 1)) return MarshalError;
    if (!stream.Get(&Damage.Cause, 4)) return MarshalError;
    if (!stream.Get(&Damage.InflictorID, 4)) return MarshalError;
    unsigned short count = 0;
    if (!stream.Get(&count, 2)) return MarshalError;
    for (unsigned int index = 0; index < (unsigned int)count; ++index) {
        // Retail seeds the temporary with SUBOBJ_ID_NONE, -1.0f, 0; every field is overwritten
        // below.
        DamageEntry entry;
        if (!stream.Get(&entry.SubObjID, 2)) return MarshalError;
        unsigned char fate = 0;
        if (!stream.Get(&fate, 1)) return MarshalError;
        if (!stream.Reserve(4, PACKET_DECODE_OVERRUN)) return MarshalError;
        entry.HitPts = *reinterpret_cast<const float*>(MarshalPtr);
        stream.CommitReadPointer(4);
        entry.Fate = (DamageEntry::SubObjFate)(unsigned int)fate;
        Damage.Entries.push_back(entry);
        ++Damage.Count;
    }
    return stream.Finish(outLength, false);
}

// RC 06b5cf10 / RS 06bf03e0.
unsigned int CServerDestroyObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&DestroyType, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5d030 / RS 06bf0500.
unsigned int CServerDestroyObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, 4)) return MarshalError;
    if (!stream.Get(&DestroyType, 1)) return MarshalError;
    return stream.Finish(outLength, false);
}

// RC 06b4b2e0 / RS 06be5e00.
CServerLaunchPacket::CServerLaunchPacket() : CDAPacket(FLPACKET_SERVER_LAUNCH) {
    Position = {0.0f, 0.0f, 0.0f};
    Orientation.w = 1.0f;
    Orientation.x = 0.0f;
    Orientation.y = 0.0f;
    Orientation.z = 0.0f;
}

// RC 06b5e770 / RS 06bf2fc0. m_Position and m_Orientation are each one reservation followed by
// an integer dword copy (06b3a160 / 06b39ec0).
unsigned int CServerLaunchPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ShipID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&LaunchObjID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&LaunchPosIndex, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Position, 12)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Orientation, 16)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5e970 / RS 06bf31c0.
unsigned int CServerLaunchPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ShipID, 4)) return MarshalError;
    if (!stream.Get(&LaunchObjID, 4)) return MarshalError;
    if (!stream.Get(&LaunchPosIndex, 4)) return MarshalError;
    if (!stream.Get(&Position, 12)) return MarshalError;
    if (!stream.Get(&Orientation, 16)) return MarshalError;
    return stream.Finish(outLength, false);
}

// RC 06b5eb10 / RS 06bf3360: prints m_Position only.
void CServerLaunchPacket::Dump(std::ostream& out) const {
    out << "   X: " << Position.x << "\n";
    out << "   Y: " << Position.y << "\n";
    out << "   Z: " << Position.z << "\n";
}

// RC 06b5fed0 / RS 06bf4aa0. Retail moves the double through the x87 stack after its 8-byte
// reservation. The destination is cached before the store and the pointer committed after it.
unsigned int CServerCharSelectVerifiedPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&RepInstance, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Reserve(8, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    const unsigned int cached = MarshalPtr;
    *reinterpret_cast<double*>(cached) = Time;
    MarshalPtr = cached + 8;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5fff0 / RS 06bf4bc0: the double is read back as two integer dwords.
unsigned int CServerCharSelectVerifiedPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&RepInstance, 4)) return MarshalError;
    if (!stream.Get(&Time, 8)) return MarshalError;
    return stream.Finish(outLength, false);
}

// RC 06b60100 / RS 06bf4cd0.
void CServerCharSelectVerifiedPacket::Dump(std::ostream& out) const {
    out << "   RepInstance: " << RepInstance << " time: " << Time << "\n";
}

// RC 06b5cc60 / RS 06bf0130.
unsigned int CServerActivateObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Activate, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ActivateParam, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5cdb0 / RS 06bf0280.
unsigned int CServerActivateObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, 4)) return MarshalError;
    if (!stream.Get(&Activate, 1)) return MarshalError;
    if (!stream.Get(&ActivateParam, 4)) return MarshalError;
    return stream.Finish(outLength, false);
}

// 0x04 CREATESHIP. RS addresses; the RC bodies are identical except the decoder's null test.

// RS 06be5340 (the block's members are built by RPCServerCreateObjectFields).
CServerCreateShipPacket::CServerCreateShipPacket()
    : CDAPacket(FLPACKET_SERVER_CREATESHIP), UsingTradelane(0), Throttle(0.0f), OwnerPlayer(0),
      GroupNameID(0), ReputationRank(0), GroupID(0), NameASize(0), NameA(nullptr),
      NameBSize(0), NameB(nullptr), DisplayNameLength(0), DisplayName(nullptr),
      Affiliation(0), Attitude(0.0f), MarkedBy(0) {
    Velocity = {0.0f, 0.0f, 0.0f};
    AngularVelocity = {0.0f, 0.0f, 0.0f};
}

// RS 06bf0c10.
CServerCreateShipPacket::~CServerCreateShipPacket() {
    if (DisplayName != nullptr) {
        ::operator delete(DisplayName);
        DisplayName = nullptr;
    }
    if (NameB != nullptr) ::operator delete(NameB);
    if (NameA != nullptr) ::operator delete(NameA);
}

// RS 06bf0da0 / RC 06b3f9b0.
unsigned int CServerCreateShipPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    // The return is discarded; the sticky error stops the next field.
    EncodeCreateObject(stream, Object);
    unsigned char flags = 0;
    if (UsingTradelane != 0) flags = CREATE_SHIP_FLAG_USING_TRADELANE;
    if (OwnerPlayer != 0) flags |= CREATE_SHIP_FLAG_OWNER_PLAYER;                                        // dword test
    if (MarkedBy != 0) flags |= CREATE_SHIP_FLAG_MARKED_BY;
    if (!stream.Put(&flags, 1)) return PACKET_ENCODE_OVERFLOW;
    // One 12-byte check, then an integer copy (06bda4c0).
    if (!stream.Put(&Velocity, 12)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char throttleByte = RPCServerQuantize127(&Throttle);
    if (!stream.Put(&throttleByte, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&GroupNameID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ReputationRank, 1)) return PACKET_ENCODE_OVERFLOW;
    if ((flags & CREATE_SHIP_FLAG_OWNER_PLAYER) != 0) {
        const unsigned char owner = (unsigned char)(OwnerPlayer & 0xff);
        if (!stream.Put(&owner, 1)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&GroupID, 2)) return PACKET_ENCODE_OVERFLOW;
        if (!SinglePlayer()) {
            // The low byte of the length, then 2 * length bytes.
            const unsigned char length =
                (unsigned char)((unsigned int)DisplayNameLength & 0xff);
            if (!stream.Put(&length, 1)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.PutBlock(DisplayName,
                    (unsigned int)DisplayNameLength << 1))
                return PACKET_ENCODE_OVERFLOW;
        }
    } else if (!SinglePlayer()) {
        if (!stream.Put(&NameASize, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(NameA, NameASize)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&NameBSize, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(NameB, NameBSize)) return PACKET_ENCODE_OVERFLOW;
    }
    if (!SinglePlayer()) {
        if (!stream.Put(&Affiliation, 4)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char attitudeByte = RPCServerQuantize127(&Attitude);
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
    DecodeCreateObject(stream, Object);
    unsigned char flags = 0;
    if (!stream.Get(&flags, 1)) return MarshalError;
    // The bits only ever SET the bytes.
    if ((flags & CREATE_SHIP_FLAG_USING_TRADELANE) != 0) UsingTradelane = 1;
    if ((flags & CREATE_SHIP_FLAG_MARKED_BY) != 0) MarkedBy = 1;
    // One 12-byte check, then an integer copy (06bda4c0).
    if (!stream.Get(&Velocity, 12)) return MarshalError;
    unsigned char throttleByte = 0;
    if (!stream.Get(&throttleByte, 1)) return MarshalError;
    RPCServerExpand127(throttleByte, &Throttle);
    if (!stream.Get(&GroupNameID, 2)) return MarshalError;
    if (!stream.Get(&ReputationRank, 1)) return MarshalError;
    if ((flags & CREATE_SHIP_FLAG_OWNER_PLAYER) != 0) {
        unsigned char owner = 0;
        if (!stream.Get(&owner, 1)) return MarshalError;
        OwnerPlayer = (unsigned int)owner;
        if (!stream.Get(&GroupID, 2)) return MarshalError;
        if (!SinglePlayer()) {
            unsigned char length = 0;
            if (!stream.Get(&length, 1)) return MarshalError;
            // Sign-extended (06bf14e1): a length byte of 0x80 or more is negative.
            DisplayNameLength = (int)(signed char)length;
            const unsigned int bytes = (unsigned int)DisplayNameLength << 1;
            // RC 06b400fb: the run is checked first (not committed); a failed allocation
            // returns 5. RS allocates before the check in retail. The port tests the room
            // before allocating (a length byte of 0x80 or more gives a size of 0xFFFFFF00 or
            // more and fails).
            if (!RPCWireFits(*this, bytes)) MarshalError = PACKET_DECODE_OVERRUN;
            if (MarshalError != 0) return MarshalError;
            DisplayName = static_cast<wchar_t*>(::operator new(bytes + 2, std::nothrow));
            if (DisplayName == nullptr) return PACKET_NO_MEMORY;
            if (!stream.Get(DisplayName, bytes)) return MarshalError;
            DisplayName[DisplayNameLength] = L'\0';
        }
    } else if (!SinglePlayer()) {
        // RS 06bec240 / RC 06b4eb30: both returns discarded.
        RPCWireDecodeOwnedBlock(*this, stream, NameASize, NameA);
        RPCWireDecodeOwnedBlock(*this, stream, NameBSize, NameB);
    }
    if (!SinglePlayer()) {
        if (!stream.Get(&Affiliation, 4)) return MarshalError;
        unsigned char attitudeByte = 0;
        if (!stream.Get(&attitudeByte, 1)) return MarshalError;
        RPCServerExpand127(attitudeByte, &Attitude);
    }
    return stream.Finish(outLength, false);
}

// ===== end SERVER 0x01..0x1f =====

// ===== SERVER 0x01..0x1f part 2 =====
// 0x03 CHARACTERINFO. RC and RS bodies are identical except the decoder's room checks and
// null tests (RC only, followed by the port). Addresses are RS unless marked.

// RS 06bd4ed0.
void RPCServerCostumeBlockFree(RPCServerCostumeBlock* block) {
    if (block->IDs != nullptr) ::operator delete(block->IDs);
    ::operator delete(block);
}

RPCServerCharacterRecord::RPCServerCharacterRecord()
    : IsRestart(0), IsAutoSave(0), DescripStrID(0), TimestampLow(0), TimestampHigh(0),
      ShipArchetype(0), Money(0), SystemID(0), BaseID(0), LocationID(0),
      VoiceID(0), Rank(0), Field_0x24c(0), HullStatusBits(0), NumKills(0),
      NumMissionFailures(0), NumMissionSuccesses(0), EquipmentCount(0), ComCostume(nullptr), BaseCostume(nullptr) {
    Name.Buffer[0] = '\0';
}

// +0x274, then +0x278; the members follow in reverse declaration order.
// Retail: 0x06bdeab2
RPCServerCharacterRecord::~RPCServerCharacterRecord() {
    if (ComCostume != nullptr) RPCServerCostumeBlockFree(ComCostume);
    if (BaseCostume != nullptr) RPCServerCostumeBlockFree(BaseCostume);
}

// Retail: 0x06bdea60
CDAPCharacterInfo::~CDAPCharacterInfo() {
    for (std::list<RPCServerCharacterRecord*>::iterator it = Records.begin();
         it != Records.end(); ++it) {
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
        block->IDs = nullptr;
        block->Count = 0;
        block->RightHand = 0;
        block->LeftHand = 0;
        block->Body = 0;
        block->Head = 0;
    }
    block->Body = source.PartIDs[1];
    block->Head = source.PartIDs[0];
    block->LeftHand = source.PartIDs[2];
    block->RightHand = source.PartIDs[3];
    block->Count = (int)source.AccessoryCount;
    if ((unsigned int)block->Count == 0)
        return block;
    block->IDs = static_cast<unsigned int*>(
        ::operator new((unsigned int)block->Count << 2, std::nothrow));
    const unsigned int* sourceIDs = &source.AccessoryIDs[0];
    for (unsigned int index = 0; index < (unsigned int)block->Count; ++index) {
        block->IDs[index] = sourceIDs[index];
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
        block->IDs = nullptr;
        block->Count = 0;
        block->RightHand = 0;
        block->LeftHand = 0;
        block->Body = 0;
        block->Head = 0;
    }
    *out = block;
    block->Body = source->Body;
    block->Head = source->Head;
    block->RightHand = source->RightHand;
    block->LeftHand = source->LeftHand;
    block->Count = source->Count;
    if ((unsigned int)block->Count == 0)
        return;
    block->IDs = static_cast<unsigned int*>(
        ::operator new((unsigned int)block->Count << 2, std::nothrow));
    for (unsigned int index = 0; index < (unsigned int)block->Count; ++index) {
        block->IDs[index] = source->IDs[index];
    }
}

// One wire record from one CharacterSet::CharacterInfo (RC 06b353cf). Retail builds it twice:
// hop 1 here into a stack list, hop 2 (RC 06b42690, = rpclocal 06d955c0) deep-copies every
// non-null value into the packet and derives +0x260 from the equipment list's size. Every hop
// re-allocates, so one hop plus that postscript yields the same record.
void RPCServerCharacterRecord::FillFromInfo(const CharacterSet::CharacterInfo* source) {
    Name = source->ID;
    IsRestart = source->IsRestart;                     // raw byte
    IsAutoSave = source->IsAutoSave;                    // raw byte
    CharacterName = source->Name;
    Description = source->Description;
    DescripStrID = source->DescripStrID;
    TimestampLow = source->TimestampLow;
    TimestampHigh = source->TimestampHigh;
    ShipArchetype = source->ShipArchetype;
    Money = (unsigned int)source->Money;
    SystemID = source->SystemID;                       // <- +0x260
    VoiceID = source->VoiceID;                        // <- +0x26c
    Rank = source->Rank;                           // <- +0x270
    BaseID = source->BaseID;                         // <- +0x264
    LocationID = source->LocationID;                     // <- +0x268
    HullStatusBits = BitCast<unsigned int>(source->HullStatus);   // integer move
    NumKills = (unsigned int)source->NumKills;             // <- +0x238
    NumMissionFailures = (unsigned int)source->NumMissionFailures;   // <- +0x240
    NumMissionSuccesses = (unsigned int)source->NumMissionSuccesses;  // <- +0x23c
    ComCostume = RPCServerCostumeBlock::FromCostume(source->ComCostume);
    BaseCostume = RPCServerCostumeBlock::FromCostume(source->BaseCostume);
    // One 0x18 record per EquipDesc, no filter.
    for (std::list<EquipDesc>::const_iterator it = source->Equipment.begin();
         it != source->Equipment.end(); ++it) {
        // The new-expression test only skips the zero stores; a null record is written
        // through, reproduced on purpose.
        RPCEquipWireRecord* e = static_cast<RPCEquipWireRecord*>(
            ::operator new(sizeof(RPCEquipWireRecord), std::nothrow));
        if (e != nullptr) {
            e->ArchID = 0;
            e->Count = 0;
            e->Health = 0.0f;
            e->ID = 0;
            e->HardpointSize = 0;
            e->Hardpoint = nullptr;
            e->Equipped = 0;
            e->Mission = 0;
        }
        e->ArchID = it->ArchID;
        e->Count = it->Count;
        e->Health = it->Health;
        e->ID = it->ID;
        e->Equipped = it->Equipped;                             // raw byte
        // EquipDesc +0x18 (bMission) copied as a raw byte.
        e->Mission = it->Mission;
        // Bare new(strlen + 1); the size is stored truncated to a word.
        const unsigned int length = (unsigned int)std::strlen(it->Hardpoint.Value) + 1;
        e->Hardpoint = static_cast<char*>(::operator new(length, std::nothrow));
        const char* text = it->Hardpoint.Value;
        char* out = e->Hardpoint;
        char value;
        do {
            value = *text++;
            *out++ = value;
        } while (value != '\0');
        e->HardpointSize = (unsigned short)length;
        Equipment.PushBack(e);
    }
    // Hop 2's postscript: +0x260 = low byte of the equipment list size, or 0.
    EquipmentCount = (Equipment.Records != nullptr)
        ? (unsigned char)(Equipment.Records->size() & 0xff) : 0u;
    // From src+0x254.
    CollisionGroups = source->CollisionGroups;
}

// HandleCharacterInfo 06bd48e7: one CharacterSet::CharacterInfo from one wire record (the
// inverse of the sender's permutation).
void RPCServerCharacterRecord::FillInfo(CharacterSet::CharacterInfo* dest) const {
    dest->ID = Name;
    dest->IsRestart = (IsRestart != 0) ? 1u : 0u;
    dest->IsAutoSave = (IsAutoSave != 0) ? 1u : 0u;
    dest->Name = CharacterName;
    dest->Description = Description;
    dest->DescripStrID = DescripStrID;
    dest->TimestampLow = TimestampLow;
    dest->TimestampHigh = TimestampHigh;
    dest->ShipArchetype = ShipArchetype;
    dest->Money = (int)Money;
    dest->VoiceID = VoiceID;                                    // -> +0x26c
    dest->Rank = Rank;                                       // -> +0x270
    dest->BaseID = BaseID;                                     // -> +0x264
    dest->LocationID = LocationID;                                 // -> +0x268
    dest->SystemID = SystemID;                                   // -> +0x260
    std::memcpy(&dest->HullStatus, &HullStatusBits, sizeof(dest->HullStatus));               // -> +0x244
    dest->NumKills = (int)NumKills;                 // -> +0x238
    dest->NumMissionFailures = (int)NumMissionFailures;       // -> +0x240
    dest->NumMissionSuccesses = (int)NumMissionSuccesses;      // -> +0x23c
    // A null block leaves the Costume as constructed; otherwise [1],[0],[3],[2], the count,
    // and an unsigned copy bounded by the count alone in retail; the decoder admits at most
    // eight; the bound re-read from the block every round.
    const RPCServerCostumeBlock* blocks[2] = { ComCostume, BaseCostume };
    Costume* costumes[2] = { &dest->ComCostume, &dest->BaseCostume };
    for (int which = 0; which < 2; ++which) {
        const RPCServerCostumeBlock* block = blocks[which];
        if (block == nullptr) continue;
        Costume& out = *costumes[which];
        out.PartIDs[1] = block->Body;
        out.PartIDs[0] = block->Head;
        out.PartIDs[3] = block->RightHand;
        out.PartIDs[2] = block->LeftHand;
        out.AccessoryCount = (unsigned int)block->Count;
        unsigned int* outIDs = &out.AccessoryIDs[0];
        for (unsigned int index = 0; index < (unsigned int)block->Count; ++index) {
            outIDs[index] = block->IDs[index];
        }
    }
    // Only the handle's list header is tested. Each element is a default EquipDesc appended to
    // +0x248, then the setters on the appended node.
    if (Equipment.Records != nullptr) {
        for (std::list<RPCEquipWireRecord*>::const_iterator it =
                 Equipment.Records->begin();
             it != Equipment.Records->end(); ++it) {
            const RPCEquipWireRecord* e = *it;
            dest->Equipment.Add(EquipDesc());
            EquipDesc& item = dest->Equipment.Back();
            item.SetArchID(e->ArchID);
            item.SetCount(e->Count);
            item.SetID(e->ID);
            item.SetEquipped(e->Equipped);                                // raw byte
            item.SetStatus(e->Health);
            // The wire byte stored raw into EquipDesc +0x18.
            std::memcpy(&item.Mission, &e->Mission, sizeof(item.Mission));
            CacheString hardpoint;
            hardpoint.Value = StringAlloc(e->Hardpoint, false);
            item.SetHardpoint(hardpoint);
        }
    }
    // Onto +0x254.
    dest->CollisionGroups = CollisionGroups;
}

// RS 06bdfb70 (packet method, = rpclocal 06d94460). The new-expression test only skips the
// ctor; the copy runs on the result either way (reproduced on purpose).
void CDAPCharacterInfo::CopyRecordsTo(std::list<RPCServerCharacterRecord*>& dest) const {
    for (std::list<RPCServerCharacterRecord*>::const_iterator it = Records.begin();
         it != Records.end(); ++it) {
        const RPCServerCharacterRecord* from = *it;
        if (from == nullptr) continue;
        RPCServerCharacterRecord* to = new (std::nothrow) RPCServerCharacterRecord();
        to->Name = from->Name;
        to->IsRestart = from->IsRestart;
        to->IsAutoSave = from->IsAutoSave;
        to->CharacterName = from->CharacterName;
        to->Description = from->Description;
        to->DescripStrID = from->DescripStrID;
        to->TimestampLow = from->TimestampLow;
        to->TimestampHigh = from->TimestampHigh;
        to->ShipArchetype = from->ShipArchetype;
        to->Money = from->Money;
        to->SystemID = from->SystemID;
        to->BaseID = from->BaseID;
        to->LocationID = from->LocationID;
        to->VoiceID = from->VoiceID;
        to->Rank = from->Rank;
        to->Field_0x24c = from->Field_0x24c;
        to->HullStatusBits = from->HullStatusBits;
        to->NumKills = from->NumKills;
        to->NumMissionFailures = from->NumMissionFailures;
        to->NumMissionSuccesses = from->NumMissionSuccesses;
        RPCServerCostumeBlock::Copy(&to->ComCostume, from->ComCostume);
        RPCServerCostumeBlock::Copy(&to->BaseCostume, from->BaseCostume);
        to->Equipment.AppendCopy(from->Equipment);
        // +0x260 = low byte of the copied list's size, or 0.
        to->EquipmentCount = (to->Equipment.Records != nullptr)
            ? (unsigned char)(to->Equipment.Records->size() & 0xff) : 0u;
        to->CollisionGroups = from->CollisionGroups;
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
        if (!stream.Put(&block->Body, 4)) return false;
        if (!stream.Put(&block->Head, 4)) return false;
        if (!stream.Put(&block->LeftHand, 4)) return false;
        if (!stream.Put(&block->RightHand, 4)) return false;
        if (!stream.Put(&block->Count, 4)) return false;
        // count dwords as one count*4 byte block, checked before the copy.
        return stream.PutBlock(block->IDs, (unsigned int)block->Count << 2);
    }
} // namespace

// RS 06be00e0 / RC 06b41aa0.
unsigned int CDAPCharacterInfo::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    // The low byte of the list size.
    const unsigned char count = (unsigned char)(Records.size() & 0xff);
    if (!stream.Put(&count, 1)) return PACKET_ENCODE_OVERFLOW;
    // A zero count skips the walk; otherwise the whole ring is walked.
    if (count != 0) {
        for (std::list<RPCServerCharacterRecord*>::const_iterator it = Records.begin();
             it != Records.end(); ++it) {
            const RPCServerCharacterRecord* record = *it;
            if (record == nullptr) continue;
            // An unbounded strlen, truncated to a word.
            const unsigned short nameLength =
                (unsigned short)std::strlen(record->Name.Buffer);
            if (!stream.Put(&nameLength, 2)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.PutBlock(record->Name.Buffer, nameLength)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->IsRestart, 1)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->IsAutoSave, 1)) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutWideText(stream, record->CharacterName)) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutWideText(stream, record->Description)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->DescripStrID, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->TimestampHigh, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->TimestampLow, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->ShipArchetype, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->Money, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->SystemID, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->BaseID, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->LocationID, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->VoiceID, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->Rank, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->Field_0x24c, 4)) return PACKET_ENCODE_OVERFLOW;
            // The hull status crosses the x87 stack.
            if (!stream.PutFloat(*reinterpret_cast<const float*>(&record->HullStatusBits)))
                return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->NumKills, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->NumMissionFailures, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->NumMissionSuccesses, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutIDBlock(stream, record->ComCostume)) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutIDBlock(stream, record->BaseCostume)) return PACKET_ENCODE_OVERFLOW;
            // The stored count byte, then the whole list.
            if (!stream.Put(&record->EquipmentCount, 1)) return PACKET_ENCODE_OVERFLOW;
            if (record->Equipment.Records != nullptr) {
                for (std::list<RPCEquipWireRecord*>::const_iterator item =
                         record->Equipment.Records->begin();
                     item != record->Equipment.Records->end(); ++item) {
                    const RPCEquipWireRecord* equipRecord = *item;
                    if (!stream.Put(&equipRecord->Count, 4)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.PutFloat(equipRecord->Health)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->ArchID, 4)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->ID, 2)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->Equipped, 1)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->Mission, 1)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->HardpointSize, 2)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.PutBlock(equipRecord->Hardpoint, equipRecord->HardpointSize))
                        return PACKET_ENCODE_OVERFLOW;
                }
            }
            const unsigned int groupCount = (unsigned int)record->CollisionGroups.size();
            if (!stream.Put(&groupCount, 4)) return PACKET_ENCODE_OVERFLOW;
            for (std::list<CollisionGroupDesc>::const_iterator group =
                     record->CollisionGroups.begin();
                 group != record->CollisionGroups.end(); ++group) {
                if (!stream.Put(&group->ID, 2)) return PACKET_ENCODE_OVERFLOW;
                if (!stream.PutFloat(group->Health)) return PACKET_ENCODE_OVERFLOW;
            }
        }
    }
    if (!stream.Put(&SaveFailureCount, 4)) return PACKET_ENCODE_OVERFLOW;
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
        if (!stream.Get(&present, 1)) return packet.MarshalError;
        if (present == 0) return 0;
        RPCServerCostumeBlock* block = static_cast<RPCServerCostumeBlock*>(
            ::operator new(sizeof(RPCServerCostumeBlock), std::nothrow));
        if (block != nullptr) {
            block->IDs = nullptr;
            block->Count = 0;
            block->RightHand = 0;
            block->LeftHand = 0;
            block->Body = 0;
            block->Head = 0;
        }
        out = block;
        if (!stream.Get(&block->Body, 4)) return packet.MarshalError;
        if (!stream.Get(&block->Head, 4)) return packet.MarshalError;
        if (!stream.Get(&block->LeftHand, 4)) return packet.MarshalError;
        if (!stream.Get(&block->RightHand, 4)) return packet.MarshalError;
        if (!stream.Get(&block->Count, 4)) return packet.MarshalError;
        // The receivers copy count ids into a block of count << 2 bytes (RS 06bdfe29) and into
        // Costume::AccessoryIDs[8] (RS 06bd4a3c, 06bd4ac1), bounded by the count alone. The port
        // fails a count above the eight slots, which also keeps count << 2 from wrapping.
        if ((unsigned int)block->Count > RPC_COSTUME_ACCESSORY_SLOTS) {
            packet.MarshalError = PACKET_DECODE_OVERRUN;
            return packet.MarshalError;
        }
        if ((unsigned int)block->Count != 0) {                      // unsigned
            const unsigned int bytes = (unsigned int)block->Count << 2;
            // RS allocates before the run is checked (never null-tested) in retail; RC checks the run
            // first. The port tests the room before allocating.
            if (!RPCWireFits(packet, bytes)) packet.MarshalError = PACKET_DECODE_OVERRUN;
            if (packet.MarshalError != 0) return packet.MarshalError;
            block->IDs = static_cast<unsigned int*>(::operator new(bytes, std::nothrow));
            if (block->IDs == nullptr) return PACKET_NO_MEMORY;
            if (!stream.Get(block->IDs, bytes)) return packet.MarshalError;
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
    if (!stream.Get(&count, 1)) return MarshalError;
    // A word counter against the byte count.
    for (unsigned short index = 0; index < (unsigned short)count; ++index) {
        // new(0x27c); null skips the whole record.
        RPCServerCharacterRecord* record = new (std::nothrow) RPCServerCharacterRecord();
        if (record == nullptr) continue;
        // Retail links the record after its last field and leaks it when one fails; the port
        // links it first, so the packet frees it.
        Records.push_back(record);
        unsigned short nameLength = 0;
        if (!stream.Get(&nameLength, 2)) return MarshalError;
        // RC 06b406c0 consumes the length word and then bounds it (0x4a); RS copies the full
        // wire length into the 0x200-byte name with no bound (06bded98..06bdedf0). Both builds
        // bound it here.
        if (nameLength >= 0x200u) return 0x4a;
        if (!stream.Get(record->Name.Buffer, nameLength)) return MarshalError;
        record->Name.Buffer[nameLength] = '\0';
        if (!stream.Get(&record->IsRestart, 1)) return MarshalError;
        if (!stream.Get(&record->IsAutoSave, 1)) return MarshalError;
        if (!RPCServerGetWideText(stream, record->CharacterName)) return MarshalError;
        if (!RPCServerGetWideText(stream, record->Description)) return MarshalError;
        if (!stream.Get(&record->DescripStrID, 4)) return MarshalError;
        if (!stream.Get(&record->TimestampHigh, 4)) return MarshalError;
        if (!stream.Get(&record->TimestampLow, 4)) return MarshalError;
        if (!stream.Get(&record->ShipArchetype, 4)) return MarshalError;
        if (!stream.Get(&record->Money, 4)) return MarshalError;
        if (!stream.Get(&record->SystemID, 4)) return MarshalError;
        if (!stream.Get(&record->BaseID, 4)) return MarshalError;
        if (!stream.Get(&record->LocationID, 4)) return MarshalError;
        if (!stream.Get(&record->VoiceID, 4)) return MarshalError;
        if (!stream.Get(&record->Rank, 4)) return MarshalError;
        if (!stream.Get(&record->Field_0x24c, 4)) return MarshalError;
        if (!stream.Get(&record->HullStatusBits, 4)) return MarshalError;     // integer move
        if (!stream.Get(&record->NumKills, 4)) return MarshalError;
        if (!stream.Get(&record->NumMissionFailures, 4)) return MarshalError;
        if (!stream.Get(&record->NumMissionSuccesses, 4)) return MarshalError;
        unsigned int error = RPCServerGetIDBlock(stream, *this, record->ComCostume);
        if (error != 0) return error;
        error = RPCServerGetIDBlock(stream, *this, record->BaseCostume);
        if (error != 0) return error;
        if (!stream.Get(&record->EquipmentCount, 1)) return MarshalError;
        // Word counter against the stored byte, re-read each round.
        for (unsigned short item = 0; item < (unsigned short)record->EquipmentCount;
             ++item) {
            // A null record skips this element's reads.
            RPCEquipWireRecord* equipRecord = static_cast<RPCEquipWireRecord*>(
                ::operator new(sizeof(RPCEquipWireRecord), std::nothrow));
            if (equipRecord == nullptr) continue;
            equipRecord->ArchID = 0;
            equipRecord->Count = 0;
            equipRecord->Health = 0.0f;
            equipRecord->ID = 0;
            equipRecord->Equipped = 0;
            equipRecord->Mission = 0;
            equipRecord->HardpointSize = 0;
            equipRecord->Hardpoint = nullptr;
            // Linked first (retail links it after its last field and leaks it on a failure).
            record->Equipment.PushBack(equipRecord);
            if (!stream.Get(&equipRecord->Count, 4)) return MarshalError;
            if (!stream.Get(&equipRecord->Health, 4)) return MarshalError;            // integer move
            if (!stream.Get(&equipRecord->ArchID, 4)) return MarshalError;
            if (!stream.Get(&equipRecord->ID, 2)) return MarshalError;
            if (!stream.Get(&equipRecord->Equipped, 1)) return MarshalError;
            if (!stream.Get(&equipRecord->Mission, 1)) return MarshalError;
            if (!stream.Get(&equipRecord->HardpointSize, 2)) return MarshalError;
            // Retail takes any 16-bit size; the receivers intern the name for the life of the
            // process. The port fails a hardpoint block above RPC_HARDPOINT_MAX_SIZE.
            if (equipRecord->HardpointSize > RPC_HARDPOINT_MAX_SIZE) {
                MarshalError = PACKET_DECODE_OVERRUN;
                return MarshalError;
            }
            // RC 06b411fc: the run is checked first, a null block returns 5. RS allocates (zero
            // bytes included) before the check in retail and has no null test. The port tests
            // the room before allocating.
            if (!RPCWireFits(*this, equipRecord->HardpointSize)) MarshalError = PACKET_DECODE_OVERRUN;
            if (MarshalError != 0) return MarshalError;
            equipRecord->Hardpoint = static_cast<char*>(::operator new(equipRecord->HardpointSize, std::nothrow));
            if (equipRecord->Hardpoint == nullptr) return PACKET_NO_MEMORY;
            if (!stream.Get(equipRecord->Hardpoint, equipRecord->HardpointSize)) return MarshalError;
            // AppendCopy (RS 06bdc94f) and StringAlloc copy a hardpoint to its terminator; retail
            // stores the bytes without looking for one. The port fails a non-empty hardpoint
            // whose last byte is not 0.
            if (equipRecord->HardpointSize != 0 && equipRecord->Hardpoint[equipRecord->HardpointSize - 1] != '\0') {
                MarshalError = PACKET_DECODE_OVERRUN;
                return MarshalError;
            }
        }
        unsigned int groupCount = 0;
        if (!stream.Get(&groupCount, 4)) return MarshalError;
        for (unsigned int group = 0; group < groupCount; ++group) {
            // The node is linked first; its value is the stack pair {count just read, residue}.
            // The low word is then overwritten, so the pad keeps the count's high half. The
            // residue is always overwritten by the Health read or the decode fails, so 0 here is
            // exact.
            CollisionGroupDesc value;
            std::memcpy(&value, &groupCount, sizeof(groupCount));
            value.Health = 0.0f;
            record->CollisionGroups.push_back(value);
            CollisionGroupDesc& linked = record->CollisionGroups.back();
            if (!stream.Get(&linked.ID, 2)) return MarshalError;
            if (!stream.Get(&linked.Health, 4)) return MarshalError;        // integer move
        }
    }
    if (!stream.Get(&SaveFailureCount, 4)) return MarshalError;
    return stream.Finish(outLength, false);
}

// RS 06bdea20 / RC 06b40340.
void CDAPCharacterInfo::Dump(std::ostream& out) const {
    if (Records.size() != 0) {
        out << "   Num Characters : " << (unsigned int)Records.size() << "\n";
    }
}

// ===== end SERVER 0x01..0x1f part 2 =====
