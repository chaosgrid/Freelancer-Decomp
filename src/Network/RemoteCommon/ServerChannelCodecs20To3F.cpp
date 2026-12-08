// The wire codecs of the server packet types 0x20..0x3f (the equipment-list members are in
// EquipmentCodecs.cpp). Compiled into both RemoteClient.dll and RemoteServer.dll. Declared
// in ServerChannelCodecs20To3F.h.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "ServerChannelCodecs.h"
#include "ServerChannelCodecs20To3F.h"
#include <new>

// ===== SERVER 0x20..0x3f =====
// Bodies compiled into both DLLs; each RC/RS pair named below differs only in addresses.

// --- 0x27 REQUESTCREATESHIPRESP: RC 06b5ba90 / 06b5bbb0, RS 06beef60 / 06bef080 ---
unsigned int CServerRequestCreateShipRespPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Success, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ShipID, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CServerRequestCreateShipRespPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Success, 1)) return MarshalError;
    if (!stream.Get(&ShipID, 4)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x2a ADJUSTATTITUDE: RC 06b5e230 / 06b5e350, RS 06bf21b0 / 06bf22d0 ---
// The float goes through x87 on encode and an integer move on decode.
unsigned int CServerAdjustAttitudePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&VibeHandle, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(Attitude)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CServerAdjustAttitudePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&VibeHandle, 4)) return MarshalError;
    if (!stream.Get(&Attitude, 4)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x2d CREATECOUNTER ---

// RC 06b4aab0 / RS 06be55d0.
CServerCreateCounterPacket::CServerCreateCounterPacket() : CDAPacket(FLPACKET_SERVER_CREATECOUNTER) {
    ArchetypeNickname = 0;
    ObjID = 0;
    OwnerPlayer = 0;
    OwnerID = 0;
    SubObjID = SUBOBJ_ID_NONE;
    Orientation.w = 1.0f;
    Orientation.x = 0.0f;
    Orientation.y = 0.0f;
    Orientation.z = 0.0f;
    Position = {0.0f, 0.0f, 0.0f};
    Velocity = {0.0f, 0.0f, 0.0f};
    AngularVelocity = {0.0f, 0.0f, 0.0f};
}

// RC 06b5dcc0 / RS 06bf1c40. The quaternion and the three vectors are integer copies
// (06b39ec0 / 06b3a160).
unsigned int CServerCreateCounterPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ArchetypeNickname, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ObjID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&OwnerPlayer, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&OwnerID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&SubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Orientation, 16)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Position, 12)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Velocity, 12)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&AngularVelocity, 12)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5dfb0 / RS 06bf1f30.
unsigned int CServerCreateCounterPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ArchetypeNickname, 4)) return MarshalError;
    if (!stream.Get(&ObjID, 4)) return MarshalError;
    if (!stream.Get(&OwnerPlayer, 4)) return MarshalError;
    if (!stream.Get(&OwnerID, 4)) return MarshalError;
    if (!stream.Get(&SubObjID, 2)) return MarshalError;
    if (!stream.Get(&Orientation, 16)) return MarshalError;
    if (!stream.Get(&Position, 12)) return MarshalError;
    if (!stream.Get(&Velocity, 12)) return MarshalError;
    if (!stream.Get(&AngularVelocity, 12)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x37 CREATEGUIDED ---

// RC 06b4a460 / RS 06be4f60: only m_Position and m_Orientation are written.
CServerCreateGuidedPacket::CServerCreateGuidedPacket() : CDAPacket(FLPACKET_SERVER_CREATEGUIDED) {
    Position = {0.0f, 0.0f, 0.0f};
    Orientation.w = 1.0f;
    Orientation.x = 0.0f;
    Orientation.y = 0.0f;
    Orientation.z = 0.0f;
}

// RC 06b5c310 / RS 06bef7e0. The small id is computed before its reservation; all four
// orientation bytes are quantized, x, y, z, w, after the m_Position commit and before the first of
// their one-byte reservations.
unsigned int CServerCreateGuidedPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned short smallID = Archetype::LargeIDToSmallID(ArchetypeNickname);
    if (!stream.Put(&smallID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&OwnerID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&SubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TargetID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TargetSubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ObjID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Position, 12)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char x = RPCServerQuantize127(&Orientation.x);
    const unsigned char y = RPCServerQuantize127(&Orientation.y);
    const unsigned char z = RPCServerQuantize127(&Orientation.z);
    const unsigned char w = RPCServerQuantize127(&Orientation.w);
    if (!stream.Put(&x, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&y, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&z, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&w, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5c640 / RS 06befb10. m_OwnerPlayer is zeroed before the first read (it is not sent).
// The four bytes are all read before any is expanded into x, y, z, w.
unsigned int CServerCreateGuidedPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    OwnerPlayer = 0;
    unsigned short smallID;
    if (!stream.Get(&smallID, 2)) return MarshalError;
    ArchetypeNickname = Archetype::SmallIDToLargeID(smallID);
    if (!stream.Get(&OwnerID, 4)) return MarshalError;
    if (!stream.Get(&SubObjID, 2)) return MarshalError;
    if (!stream.Get(&TargetID, 4)) return MarshalError;
    if (!stream.Get(&TargetSubObjID, 2)) return MarshalError;
    if (!stream.Get(&ObjID, 4)) return MarshalError;
    if (!stream.Get(&Position, 12)) return MarshalError;
    unsigned char x;
    unsigned char y;
    unsigned char z;
    unsigned char w;
    if (!stream.Get(&x, 1)) return MarshalError;
    if (!stream.Get(&y, 1)) return MarshalError;
    if (!stream.Get(&z, 1)) return MarshalError;
    if (!stream.Get(&w, 1)) return MarshalError;
    RPCServerExpand127(x, &Orientation.x);
    RPCServerExpand127(y, &Orientation.y);
    RPCServerExpand127(z, &Orientation.z);
    RPCServerExpand127(w, &Orientation.w);
    return stream.Finish(outLength, false);
}

// --- 0x22 SYSTEM_SWITCH_IN ---

// RC 06b4a790 / RS 06be5290.
CServerSystemSwitchInPacket::CServerSystemSwitchInPacket() : CDAPacket(FLPACKET_SERVER_SYSTEM_SWITCH_IN) {
    Position = {0.0f, 0.0f, 0.0f};
    Orientation.w = 1.0f;
    Orientation.x = 0.0f;
    Orientation.y = 0.0f;
    Orientation.z = 0.0f;
}

// RC 06b5d3d0 / RS 06bf08a0. Vector/quaternion are integer copies (06b3a160 / 06b39ec0).
unsigned int CServerSystemSwitchInPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ShipID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&JumpObjTypeBits, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Position, 12)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Orientation, 16)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5d5a0 / RS 06bf0a70.
unsigned int CServerSystemSwitchInPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ShipID, 4)) return MarshalError;
    if (!stream.Get(&JumpObjTypeBits, 4)) return MarshalError;
    if (!stream.Get(&Position, 12)) return MarshalError;
    if (!stream.Get(&Orientation, 16)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x31 EXPLODEASTEROIDMINE ---

// RC 06b4ab90 / RS 06be56b0: +0x20..+0x2c = 0 as dwords.
CServerExplodeAsteroidMinePacket::CServerExplodeAsteroidMinePacket()
    : CDAPacket(FLPACKET_SERVER_EXPLODEASTEROIDMINE) {
    MineID = 0;
    std::memset(&Position, 0, sizeof(Position));
}

// RC 06b42c90 / RS 06bdb9a0: m_Position is an integer copy (06b3a160).
unsigned int CServerExplodeAsteroidMinePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&MineID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Position, 12)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b42de0 / RS 06bdbaf0.
unsigned int CServerExplodeAsteroidMinePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&MineID, 4)) return MarshalError;
    if (!stream.Get(&Position, 12)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x38 ITEMTRACTORED ---

// RC 06b4a510 / RS 06be5010.
CServerItemTractoredPacket::CServerItemTractoredPacket() : CDAPacket(FLPACKET_SERVER_ITEMTRACTORED) {
    LootID = 0;
    ShipID = 0;
    TractorEquipID = 0;
    UnitsTaken = 0;
}

// RC 06b5c980 / RS 06befe50.
unsigned int CServerItemTractoredPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&LootID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ShipID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TractorEquipID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&UnitsTaken, 2)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5cb00 / RS 06beffd0.
unsigned int CServerItemTractoredPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&LootID, 4)) return MarshalError;
    if (!stream.Get(&ShipID, 4)) return MarshalError;
    if (!stream.Get(&TractorEquipID, 2)) return MarshalError;
    if (!stream.Get(&UnitsTaken, 2)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x2e SETADDITEM ---

// RC 06b49e60 / RS 06be4920.
CServerSetAddItemPacket::CServerSetAddItemPacket() : CDAPacket(FLPACKET_SERVER_SETADDITEM) {
    HardpointSize = 0;
    Mission = 0;
    Hardpoint = nullptr;
}

// RC 06b3c800 / RS 06bee710.
CServerSetAddItemPacket::~CServerSetAddItemPacket() {
    if (Hardpoint != nullptr) ::operator delete(Hardpoint);
}

// RC 06b3cd50.
void CServerSetAddItemPacket::SetHardpoint(const char* source, unsigned int length) {
    if (length == 0 || source == nullptr) return;
    const unsigned int size = length + 1;
    Hardpoint = static_cast<char*>(::operator new(size, std::nothrow));
    std::memcpy(Hardpoint, source, size);
    HardpointSize = size;
}

// RC 06b3c850 / RS 06bee740. m_Health goes through x87.
unsigned int CServerSetAddItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ArchID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Count, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(Health)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Equipped, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Mission, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&AddResult, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&HardpointSize, 4)) return PACKET_ENCODE_OVERFLOW;
    if (HardpointSize != 0) {
        if (!stream.PutBlock(Hardpoint, HardpointSize)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b3cad0 / RS 06bee9c0. m_Health is an integer move here. The hardpoint block: RC checks
// cursor + size WITHOUT committing (0x17) and returns 5 on a failed allocation; RS allocates
// with no prior check and no null test in retail.
unsigned int CServerSetAddItemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ArchID, 4)) return MarshalError;
    if (!stream.Get(&ID, 4)) return MarshalError;
    if (!stream.Get(&Count, 4)) return MarshalError;
    if (!stream.Get(&Health, 4)) return MarshalError;
    if (!stream.Get(&Equipped, 1)) return MarshalError;
    if (!stream.Get(&Mission, 1)) return MarshalError;
    if (!stream.Get(&AddResult, 4)) return MarshalError;
    if (!stream.Get(&HardpointSize, 4)) return MarshalError;
    if (HardpointSize != 0) {
        // Retail takes any 32-bit size (one block can fill StringAlloc's pool); the port fails a
        // hardpoint block above RPC_HARDPOINT_MAX_SIZE.
        if (HardpointSize > RPC_HARDPOINT_MAX_SIZE) {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        // RS allocates with no prior check in retail; the port tests the room before allocating.
        if (!RPCWireFits(*this, HardpointSize)) MarshalError = PACKET_DECODE_OVERRUN;
        if (MarshalError != 0) return MarshalError;
        Hardpoint = static_cast<char*>(::operator new(HardpointSize, std::nothrow));
        if (Hardpoint == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(Hardpoint, HardpointSize)) return MarshalError;
        // StringAlloc (RemoteServer's receiver) runs strlen on the hardpoint; retail stores the
        // bytes without looking for a terminator. The port fails one whose last byte is not 0.
        if (Hardpoint[HardpointSize - 1] != '\0') {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
    }
    return stream.Finish(outLength, false);
}

// --- 0x32 REQUESTSPACESCRIPT ---

// RC 06b4b990 / RS 06be64b0.
CServerRequestSpaceScriptPacket::CServerRequestSpaceScriptPacket()
    : CDAPacket(FLPACKET_SERVER_REQUESTSPACESCRIPT) {
    ObjectID = 0;
    Position[0] = 0;
    Position[1] = 0;
    Position[2] = 0;
    Mode = 1;
    Name = nullptr;
    // Retail leaves nameSize as the heap block held it, and SetName does not write it for an
    // empty name; Encode then sends that value and, when it is not 0, copies that many bytes
    // from the null m_Name. The port starts it at 0, the size of no name.
    NameSize = 0;
}

// RC 06b43ed0.
CServerRequestSpaceScriptPacket::~CServerRequestSpaceScriptPacket() {
    if (Name != nullptr) ::operator delete(Name);
}

// RC 06b44240.
void CServerRequestSpaceScriptPacket::SetName(const char* source, unsigned int length) {
    if (length == 0 || source == nullptr) return;
    if (Name != nullptr) ::operator delete(Name);
    const unsigned int size = length + 1;
    Name = static_cast<char*>(::operator new(size, std::nothrow));
    std::memcpy(Name, source, size);
    NameSize = size;
}

// RC 06b43f20 / RS 06bf4780.
unsigned int CServerRequestSpaceScriptPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&NameSize, 4)) return PACKET_ENCODE_OVERFLOW;
    if (NameSize != 0) {
        if (!stream.PutBlock(Name, NameSize)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RS 06bf48f0 copies the name into m_Name with no allocation at all. RC 06b44090 checks the name
// block without committing (0x17), frees the old m_Name and allocates (null -> 5). The port
// skips the name and keeps m_Name null.
unsigned int CServerRequestSpaceScriptPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, 4)) return MarshalError;
    if (!stream.Get(&NameSize, 4)) return MarshalError;
    if (NameSize != 0) {
        // RS 06bf49af..06bf49bf copies the name to the packet's m_Name, which nothing allocated,
        // and faults. The port reads past the name's bytes when they lie inside the block and
        // leaves m_Name null: the request is handled as one without a name.
        if (!stream.Reserve(NameSize, PACKET_DECODE_OVERRUN)) return MarshalError;
        stream.CommitReadPointer(NameSize);
    }
    return stream.Finish(outLength, false);
}

// --- 0x33 SETMISSIONOBJECTIVESTATE ---

// RC 06b5ebc0 / RS 06bf3410.
unsigned int CServerSetMissionObjectiveStatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&MissionID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ObjectiveIndex, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&State, 2)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5ed10 / RS 06bf3560.
unsigned int CServerSetMissionObjectiveStatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&MissionID, 4)) return MarshalError;
    if (!stream.Get(&ObjectiveIndex, 4)) return MarshalError;
    if (!stream.Get(&State, 2)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x34 REPLACEMISSIONOBJECTIVE ---

// RC 06b4b5c0 / RS 06be60e0.
CServerReplaceMissionObjectivePacket::~CServerReplaceMissionObjectivePacket() {
    if (TextData != nullptr) ::operator delete(TextData);
}

// RC 06b5f320 / RS 06bf3b70: the block goes out even when textSize is 0.
unsigned int CServerReplaceMissionObjectivePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&MissionID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ObjectiveIndex, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TextSize, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(TextData, TextSize)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5f4a0 / RS 06bf3cf0: the block helper's status is discarded and 0 is stored over
// marshalError (RS 06bf3d9a), so an overrunning block decodes as success. The port returns
// the helper's failure.
unsigned int CServerReplaceMissionObjectivePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&MissionID, 4)) return MarshalError;
    if (!stream.Get(&ObjectiveIndex, 4)) return MarshalError;
    const unsigned int result = RPCWireDecodeOwnedBlock(*this, stream, TextSize, TextData);
    if (result != 0) return result;
    return stream.Finish(outLength, false);
}

// --- 0x35 SETMISSIONOBJECTIVES ---

// RC 06b4b8c0 / RS 06be63e0.
CServerSetMissionObjectivesPacket::CServerSetMissionObjectivesPacket()
    : CDAPacket(FLPACKET_SERVER_SETMISSIONOBJECTIVES) {
    Count = 0;
}

// RC 06b44d20 / RS 06bdaad0: the records here; Description and Title free themselves.
CServerSetMissionObjectivesPacket::~CServerSetMissionObjectivesPacket() {
    for (std::list<RPCServerMissionObjectiveRecord*>::iterator it = Objectives.begin();
         it != Objectives.end(); ++it) {
        RPCServerMissionObjectiveRecord* record = *it;
        if (record != nullptr) {
            if (record->Data != nullptr) ::operator delete(record->Data);
            ::operator delete(record);
        }
    }
    Objectives.clear();
}

// RC 06b44e20.
void CServerSetMissionObjectivesPacket::PushObjective(RPCServerMissionObjectiveRecord* record) {
    if (record == nullptr) return;
    Objectives.push_back(record);
    ++Count;
}

// RS 06bdac30.
RPCServerMissionObjectiveRecord* CServerSetMissionObjectivesPacket::ObjectiveAt(
    unsigned int index) const {
    unsigned int at = 0;
    for (std::list<RPCServerMissionObjectiveRecord*>::const_iterator it = Objectives.begin();
         it != Objectives.end(); ++it, ++at) {
        if (at == index) return *it;
    }
    return nullptr;
}

// RC 06b44ea0 / RS 06bdac60. The records go out only when m_Count is non-zero; the loop
// then runs to the end of the list, not to m_Count, and reads each record without a
// null test.
unsigned int CServerSetMissionObjectivesPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&MissionID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Count, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&MissionType, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Title.Size, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(Title.Data, Title.Size)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Description.Size, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(Description.Data, Description.Size)) return PACKET_ENCODE_OVERFLOW;
    if (Count != 0) {
        for (std::list<RPCServerMissionObjectiveRecord*>::const_iterator it = Objectives.begin();
             it != Objectives.end(); ++it) {
            const RPCServerMissionObjectiveRecord* record = *it;
            if (!stream.Put(&record->State, 1)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->Size, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.PutBlock(record->Data, record->Size)) return PACKET_ENCODE_OVERFLOW;
        }
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b451e0 returns 0x17 when either text block helper fails; RS 06bdafa0 ignores both
// results and stores 0 over marshalError at the end (06bdb141). The port returns the failure
// in both builds. A null record is written through; retail leaks a record whose block fails,
// the port links it first so the packet frees it. m_Count is not touched.
unsigned int CServerSetMissionObjectivesPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&MissionID, 4)) return MarshalError;
    if (!stream.Get(&Count, 4)) return MarshalError;
    if (!stream.Get(&MissionType, 4)) return MarshalError;
    if (RPCWireDecodeOwnedBlock(*this, stream, Title.Size, Title.Data) != 0) return PACKET_DECODE_OVERRUN;
    if (RPCWireDecodeOwnedBlock(*this, stream, Description.Size, Description.Data) != 0) return PACKET_DECODE_OVERRUN;
    for (unsigned int index = 0; index < Count; ++index) {
        RPCServerMissionObjectiveRecord* record = static_cast<RPCServerMissionObjectiveRecord*>(
            ::operator new(sizeof(RPCServerMissionObjectiveRecord), std::nothrow));
        if (record != nullptr) {
            record->Size = 0;
            record->Data = nullptr;
        }
        Objectives.push_back(record);
        if (!stream.Get(&record->State, 1)) return MarshalError;
        if (RPCWireDecodeOwnedBlock(*this, stream, record->Size, record->Data) != 0) return PACKET_DECODE_OVERRUN;
    }
    return stream.Finish(outLength, false);
}

// --- 0x3c REPAIROBJECT ---

// RC 06b4c4d0 / RS 06be70d0.
CServerRepairObjectPacket::CServerRepairObjectPacket() : CDAPacket(FLPACKET_SERVER_REPAIROBJECT) {
    ObjectID = 0;
    EquipID = 0;
    Points = 0;
}

// RC 06b61970 / RS 06bf7b50.
unsigned int CServerRepairObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&EquipID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Points, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b61ac0 / RS 06bf7ca0.
unsigned int CServerRepairObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, 4)) return MarshalError;
    if (!stream.Get(&EquipID, 4)) return MarshalError;
    if (!stream.Get(&Points, 4)) return MarshalError;
    return stream.Finish(outLength, false);
}

// RC 06b61bf0 / RS 06bf7dd0: operator<<(unsigned) for the two ids, operator<<(int) for m_Points.
void CServerRepairObjectPacket::Dump(std::ostream& out) const {
    out << "   Object ID  : " << ObjectID << "\n";
    out << "   Equip ID   : " << EquipID << "\n";
    out << "   Points     : " << Points << "\n";
}

// --- 0x28 CREATELOOT ---

// RC 06b44b40 (list node 0x50 bytes).
void CServerCreateLootPacket::AddLoot(const RPCServerLootRecord& record) {
    Loot.push_back(record);
}

// RC 06b442a0 / RS 06bddfd0. The list size goes out as a byte; when that byte is zero no
// record is written, otherwise the walk covers the whole list. Each small id is computed
// before its reservation. velocity and orientation travel only in single player.
unsigned int CServerCreateLootPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&OwnerID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Kind, 1)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char count = (unsigned char)Loot.size();
    if (!stream.Put(&count, 1)) return PACKET_ENCODE_OVERFLOW;
    if (count != 0) {
        for (std::list<RPCServerLootRecord>::const_iterator it = Loot.begin();
            it != Loot.end(); ++it) {
            const RPCServerLootRecord& record = *it;
            if (!stream.Put(&record.LootID, 4)) return PACKET_ENCODE_OVERFLOW;
            const unsigned short contentsID = Archetype::LargeIDToSmallID(record.ContentsNickname);
            if (!stream.Put(&contentsID, 2)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.PutFloat(record.ContentsHitPts)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.Units, 2)) return PACKET_ENCODE_OVERFLOW;
            const unsigned short containerID = Archetype::LargeIDToSmallID(record.ContainerNickname);
            if (!stream.Put(&containerID, 2)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.PutFloat(record.HitPts)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.NameOverride, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.Position, 12)) return PACKET_ENCODE_OVERFLOW;
            if (SinglePlayer()) {
                if (!stream.Put(&record.Velocity, 12)) return PACKET_ENCODE_OVERFLOW;
                if (!stream.Put(&record.Orientation, 16)) return PACKET_ENCODE_OVERFLOW;
            }
            if (!stream.Put(&record.MarkedBy, 1)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.Temporary, 1)) return PACKET_ENCODE_OVERFLOW;
        }
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b44700 / RS 06bde430. Per record a zeroed record (06b44ba0) is appended first, then the
// fields are read straight into the node, so a field failure leaves it in the list. Floats are
// integer copies.
unsigned int CServerCreateLootPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&OwnerID, 4)) return MarshalError;
    if (!stream.Get(&Kind, 1)) return MarshalError;
    unsigned char count;
    if (!stream.Get(&count, 1)) return MarshalError;
    for (unsigned char index = 0; index < count; ++index) {
        RPCServerLootRecord fresh;
        fresh.LootID = 0;
        fresh.ContentsNickname = 0;
        fresh.ContentsHitPts = 0.0f;
        fresh.Units = 0;
        fresh.ContainerNickname = 0;
        fresh.HitPts = 0.0f;
        fresh.NameOverride = 0;
        std::memset(&fresh.Position, 0, sizeof(fresh.Position));
        std::memset(&fresh.Velocity, 0, sizeof(fresh.Velocity));
        fresh.Orientation.w = 1.0f;
        fresh.Orientation.x = 0.0f;
        fresh.Orientation.y = 0.0f;
        fresh.Orientation.z = 0.0f;
        fresh.MarkedBy = 0;
        fresh.Temporary = 0;
        Loot.push_back(fresh);
        RPCServerLootRecord& record = Loot.back();
        if (!stream.Get(&record.LootID, 4)) return MarshalError;
        unsigned short contentsID;
        if (!stream.Get(&contentsID, 2)) return MarshalError;
        record.ContentsNickname = Archetype::SmallIDToLargeID(contentsID);
        if (!stream.Get(&record.ContentsHitPts, 4)) return MarshalError;
        if (!stream.Get(&record.Units, 2)) return MarshalError;
        unsigned short containerID;
        if (!stream.Get(&containerID, 2)) return MarshalError;
        record.ContainerNickname = Archetype::SmallIDToLargeID(containerID);
        if (!stream.Get(&record.HitPts, 4)) return MarshalError;
        if (!stream.Get(&record.NameOverride, 4)) return MarshalError;
        if (!stream.Get(&record.Position, 12)) return MarshalError;
        if (SinglePlayer()) {
            if (!stream.Get(&record.Velocity, 12)) return MarshalError;
            if (!stream.Get(&record.Orientation, 16)) return MarshalError;
        }
        if (!stream.Get(&record.MarkedBy, 1)) return MarshalError;
        if (!stream.Get(&record.Temporary, 1)) return MarshalError;
    }
    return stream.Finish(outLength, false);
}

// --- relation lists (0x29, 0x2b) ---

// RC 06b3f6c0 / 06b43da0, RS 06bddef0 / 06bdd430.
void RPCServerRelationListAppendCopy(std::list< Reputation::Relation*>& dest,
    const std::list< Reputation::Relation*>& source) {
    for (std::list< Reputation::Relation*>::const_iterator it = source.begin();
        it != source.end(); ++it) {
        const Reputation::Relation* from = *it;
        if (from == nullptr) continue;
        Reputation::Relation* copy = static_cast< Reputation::Relation*>(
            ::operator new(sizeof(Reputation::Relation), std::nothrow));
        std::memcpy(&copy->Feeling, &from->Feeling, sizeof(copy->Feeling));
        copy->GroupID = from->GroupID;
        dest.push_back(copy);
    }
}

// --- 0x29 SETREPUTATION ---

// RC 06b4af30 / RS 06be5a50.
CServerSetReputationPacket::CServerSetReputationPacket() : CDAPacket(FLPACKET_SERVER_SETREPUTATION) {
    Attitude = 0.0f;
    MaskAffiliation = SET_REPUTATION_MASK_AFFILIATION;
    MaskNames = SET_REPUTATION_MASK_NAMES;
    MaskDisplayName = SET_REPUTATION_MASK_DISPLAY_NAME;
    MaskRelationsByte = SET_REPUTATION_MASK_RELATIONS_BYTE;
    MaskRelationsWord = SET_REPUTATION_MASK_RELATIONS_WORD;
    Flags = 0;
    Target = 0;
    Affiliation = NO_AFFILIATION;
    DisplayNameLength = 0;
    DisplayName = nullptr;
}

// RC 06b3ed00 / RS 06bdd4e0; nameB and nameA free themselves.
CServerSetReputationPacket::~CServerSetReputationPacket() {
    for (std::list< Reputation::Relation*>::iterator it = Relations.begin();
        it != Relations.end(); ++it) {
        if (*it != nullptr) ::operator delete(*it);
    }
    if (DisplayName != nullptr) ::operator delete(DisplayName);
    Relations.clear();
}

// RC 06b3f670.
void CServerSetReputationPacket::SetDisplayName(const wchar_t* source, unsigned int length) {
    if (source == nullptr || length == 0) return;
    const unsigned int count = length + 1;
    DisplayName = static_cast<wchar_t*>(::operator new(count * 4, std::nothrow));
    std::memcpy(DisplayName, source, count * 2);
    DisplayNameLength = (int)count;
}

// RC 06b3ee10 / RS 06bdd5e0. m_Flags is rebuilt on every encode: affiliation != -1 sets
// the low byte of maskAffiliation; in single player a non-zero displayNameLength sets
// maskDisplayName, a non-zero first dword of either flattened block sets maskNames (both
// blocks are read without a null test, reproduced on purpose), and a non-zero list size
// sets maskRelationsWord when it is above 0xff (signed compare), maskRelationsByte
// otherwise. The relation count is the list size only in single player (0 otherwise).
// The presence tests use the low byte of each mask.
unsigned int CServerSetReputationPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    unsigned int relationCount = 0;
    Flags = 0;
    if (Affiliation != NO_AFFILIATION) {
        Flags = (unsigned char)MaskAffiliation;
    }
    if (SinglePlayer()) {
        if (DisplayNameLength != 0) {
            Flags = (unsigned char)(Flags | (unsigned char)MaskDisplayName);
        }
        unsigned int firstA;
        unsigned int firstB;
        std::memcpy(&firstA, NameA.Data, sizeof(firstA));
        bool names = firstA != 0;
        if (!names) {
            std::memcpy(&firstB, NameB.Data, sizeof(firstB));
            names = firstB != 0;
        }
        if (names) {
            Flags = (unsigned char)(Flags | (unsigned char)MaskNames);
        }
        relationCount = (unsigned int)Relations.size();
        if (relationCount != 0) {
            if ((int)relationCount > 0xff) {
                Flags = (unsigned char)(Flags | (unsigned char)MaskRelationsWord);
            } else {
                Flags = (unsigned char)(Flags | (unsigned char)MaskRelationsByte);
            }
        }
    }
    if (!stream.Put(&Flags, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Target, 4)) return PACKET_ENCODE_OVERFLOW;
    if (((unsigned char)MaskAffiliation & Flags) != 0) {
        if (!stream.Put(&Affiliation, 4)) return PACKET_ENCODE_OVERFLOW;
    }
    if (((unsigned char)MaskDisplayName & Flags) != 0) {
        const unsigned char length = (unsigned char)DisplayNameLength;
        if (!stream.Put(&length, 1)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(DisplayName, (unsigned int)DisplayNameLength << 1)) {
            return PACKET_ENCODE_OVERFLOW;
        }
    }
    if (((unsigned char)MaskNames & Flags) != 0) {
        if (!stream.Put(&NameA.Size, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(NameA.Data, NameA.Size)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&NameB.Size, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(NameB.Data, NameB.Size)) return PACKET_ENCODE_OVERFLOW;
    }
    if (IsMPServer()) {
        if (!stream.PutFloat(Attitude)) return PACKET_ENCODE_OVERFLOW;
    } else if (relationCount != 0) {
        if (((unsigned char)MaskRelationsWord & Flags) != 0) {
            const unsigned short count = (unsigned short)relationCount;
            if (!stream.Put(&count, 2)) return PACKET_ENCODE_OVERFLOW;
        } else {
            const unsigned char count = (unsigned char)relationCount;
            if (!stream.Put(&count, 1)) return PACKET_ENCODE_OVERFLOW;
        }
        for (std::list< Reputation::Relation*>::const_iterator it = Relations.begin();
            it != Relations.end(); ++it) {
            const Reputation::Relation* relation = *it;
            if (!stream.PutFloat(relation->Feeling)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&relation->GroupID, 4)) return PACKET_ENCODE_OVERFLOW;
        }
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b3f290 / RS 06bdda60. affiliation is -1 when its bit is clear. In single player: the
// display name (signed byte length; RC checks the room before allocating, the RS copy allocates
// first; neither tests the allocation), the two FmtStr blocks (results discarded), then the
// relations (allocations not null-tested). Otherwise attitude as an integer copy. 0 is stored
// over marshalError at the end, so a failed block still decodes as success. Reproduced on
// purpose.
unsigned int CServerSetReputationPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Flags, 1)) return MarshalError;
    if (!stream.Get(&Target, 4)) return MarshalError;
    if (((unsigned char)MaskAffiliation & Flags) != 0) {
        if (!stream.Get(&Affiliation, 4)) return MarshalError;
    } else {
        Affiliation = NO_AFFILIATION;
    }
    if (SinglePlayer()) {
        if (((unsigned char)MaskDisplayName & Flags) != 0) {
            signed char length;
            if (!stream.Get(&length, 1)) return MarshalError;
            DisplayNameLength = (int)length;
            if (MarshalCursor + ((unsigned int)DisplayNameLength << 1) > MarshalLimit) {
                MarshalError = PACKET_DECODE_OVERRUN;
            }
            if (MarshalError != 0) return MarshalError;
            DisplayName = static_cast<wchar_t*>(::operator new(
                (unsigned int)DisplayNameLength * 4 + 4u, std::nothrow));
            if (!stream.Get(DisplayName, (unsigned int)DisplayNameLength << 1)) {
                return MarshalError;
            }
            DisplayName[DisplayNameLength] = 0;
        } else {
            DisplayNameLength = 0;
        }
        if (((unsigned char)MaskNames & Flags) != 0) {
            RPCWireDecodeOwnedBlock(*this, stream, NameA.Size, NameA.Data);
            RPCWireDecodeOwnedBlock(*this, stream, NameB.Size, NameB.Data);
        }
    }
    // Retail calls SinglePlayer() a second time here (RC 06b3f466, RS 06bddc14).
    if (SinglePlayer()) {
        const unsigned int present = (unsigned int)Flags;
        if ((present & (MaskRelationsByte | MaskRelationsWord)) != 0) {
            unsigned int count;
            if ((present & MaskRelationsWord) != 0) {
                unsigned short word;
                if (!stream.Get(&word, 2)) return MarshalError;
                count = word;
            } else {
                unsigned char byte;
                if (!stream.Get(&byte, 1)) return MarshalError;
                count = byte;
            }
            for (unsigned int index = 0; index < count; ++index) {
                Reputation::Relation* relation = static_cast< Reputation::Relation*>(
                    ::operator new(sizeof(Reputation::Relation), std::nothrow));
                if (!stream.Get(&relation->Feeling, 4)) return MarshalError;
                if (!stream.Get(&relation->GroupID, 4)) return MarshalError;
                Relations.push_back(relation);
            }
        }
    } else {
        if (!stream.Get(&Attitude, 4)) return MarshalError;
    }
    MarshalError = 0;
    return stream.Finish(outLength, false);
}

// RC 06b3f7c0 / RS 06bddf70: both values through operator<<(unsigned).
void CServerSetReputationPacket::Dump(std::ostream& out) const {
    out << "   Target     : " << Target << "\n";
    out << "   Affiliation: " << Affiliation << "\n";
}

// --- 0x2b SETGROUPFEELINGS ---

// RC 06b43870 / RS (06bdcf40's body).
CServerSetGroupFeelingsPacket::~CServerSetGroupFeelingsPacket() {
    for (std::list< Reputation::Relation*>::iterator it = Relations.begin();
        it != Relations.end(); ++it) {
        if (*it != nullptr) ::operator delete(*it);
    }
    if (Name != nullptr) ::operator delete(Name);
    Relations.clear();
}

// RC 06b43920.
void CServerSetGroupFeelingsPacket::SetName(const char* source, unsigned int size) {
    if (Name != nullptr) ::operator delete(Name);
    Name = static_cast<char*>(::operator new(size, std::nothrow));
    std::strncpy(Name, source, size);
    NameSize = size;
}

// RC 06b43960 / RS 06bdcfa0. No count is written (see the class comment); the relation
// walk runs only when the low word of the list size is non-zero and skips null entries.
unsigned int CServerSetGroupFeelingsPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&NameSize, 4)) return PACKET_ENCODE_OVERFLOW;
    if (NameSize > 0) {                                                // unsigned
        if (!stream.PutBlock(Name, NameSize)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((unsigned short)Relations.size() > 0) {
        for (std::list< Reputation::Relation*>::const_iterator it = Relations.begin();
            it != Relations.end(); ++it) {
            const Reputation::Relation* relation = *it;
            if (relation == nullptr) continue;
            if (!stream.PutFloat(relation->Feeling)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&relation->GroupID, 4)) return PACKET_ENCODE_OVERFLOW;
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
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&NameSize, 4)) return MarshalError;
    // The receiver copies nameSize bytes into the 16-byte name of ServerSetGroupFeelingsInfo
    // (strncpy, RS 06bd16c9..06bd16e1, a stack field). The port fails a larger size.
    if (NameSize > sizeof(ServerSetGroupFeelingsInfo::Name)) {
        MarshalError = PACKET_DECODE_OVERRUN;
        return MarshalError;
    }
    if (NameSize > 0) {
        if (!RPCWireFits(*this, NameSize)) MarshalError = PACKET_DECODE_OVERRUN;
        if (MarshalError != 0) return MarshalError;
        Name = static_cast<char*>(::operator new(NameSize, std::nothrow));
        if (Name == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(Name, NameSize)) return MarshalError;
    }
    unsigned short count;
    if (!stream.Get(&count, 2)) return MarshalError;
    for (unsigned short index = 0; index < count; ++index) {
        Reputation::Relation* relation = static_cast< Reputation::Relation*>(
            ::operator new(sizeof(Reputation::Relation), std::nothrow));
        // Linked first (retail links it after both fields and leaks it on a failure).
        Relations.push_back(relation);
        if (!stream.Get(&relation->Feeling, 4)) return MarshalError;
        if (!stream.Get(&relation->GroupID, 4)) return MarshalError;
    }
    return stream.Finish(outLength, false);
}

// --- 0x2c CREATEMINE ---

// RC 06b4a9e0 / RS 06be5500.
CServerCreateMinePacket::CServerCreateMinePacket() : CDAPacket(FLPACKET_SERVER_CREATEMINE) {
    ObjID = 0;
    ArchetypeNickname = 0;
    OwnerID = 0;
    SubObjID = 0;
    Orientation.w = 1.0f;
    Orientation.x = 0.0f;
    Orientation.y = 0.0f;
    Orientation.z = 0.0f;
    Position = {0.0f, 0.0f, 0.0f};
    Velocity = {0.0f, 0.0f, 0.0f};
    AngularVelocity = {0.0f, 0.0f, 0.0f};
    OwnerPlayer = 0;
}

// RC 06b5d740 / RS 06bf16c0. The small id is computed before its reservation; the last three
// blocks (integer copies) go out only in single player.
unsigned int CServerCreateMinePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjID, 4)) return PACKET_ENCODE_OVERFLOW;
    const unsigned short smallID = Archetype::LargeIDToSmallID(ArchetypeNickname);
    if (!stream.Put(&smallID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&OwnerID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&SubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Position, 12)) return PACKET_ENCODE_OVERFLOW;
    if (SinglePlayer()) {
        if (!stream.Put(&Orientation, 16)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&Velocity, 12)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&AngularVelocity, 12)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5da40 / RS 06bf19c0. m_OwnerPlayer (+0x44) is zeroed right before the end helper, on
// both single-player paths.
unsigned int CServerCreateMinePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjID, 4)) return MarshalError;
    unsigned short smallID;
    if (!stream.Get(&smallID, 2)) return MarshalError;
    ArchetypeNickname = Archetype::SmallIDToLargeID(smallID);
    if (!stream.Get(&OwnerID, 4)) return MarshalError;
    if (!stream.Get(&SubObjID, 2)) return MarshalError;
    if (!stream.Get(&Position, 12)) return MarshalError;
    if (SinglePlayer()) {
        if (!stream.Get(&Orientation, 16)) return MarshalError;
        if (!stream.Get(&Velocity, 12)) return MarshalError;
        if (!stream.Get(&AngularVelocity, 12)) return MarshalError;
    }
    OwnerPlayer = 0;
    return stream.Finish(outLength, false);
}

// --- 0x3d REMOTEOBJECTCARGOUPDATE ---

// RC 06b454c0 / RS 06bda7f0. The equipment helper's non-zero result is returned as is.
unsigned int CServerRemoteObjectCargoUpdatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Flag, 1)) return PACKET_ENCODE_OVERFLOW;
    const unsigned int result = EncodeEquipment(stream);
    if (result != 0) return result;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b455f0 / RS 06bda920.
unsigned int CServerRemoteObjectCargoUpdatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, 4)) return MarshalError;
    if (!stream.Get(&Flag, 1)) return MarshalError;
    const unsigned int result = DecodeEquipment(stream);
    if (result != 0) return result;
    return stream.Finish(outLength, false);
}

// ===== end SERVER 0x20..0x3f =====
