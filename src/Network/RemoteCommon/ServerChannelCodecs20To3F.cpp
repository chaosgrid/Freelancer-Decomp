// The wire codecs of the server packet types 0x20..0x3f (the equipment-list members are in
// EquipmentCodecs.cpp). Compiled into both RemoteClient.dll and RemoteServer.dll. Declared
// in ServerChannelCodecs20To3F.h.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "ServerChannelCodecs.h"
#include "ServerChannelCodecs20To3F.h"
#include <new>

// ===== SERVER 0x20..0x3f =====
// Bodies compiled into both DLLs, the same in both.

// --- 0x27 REQUESTCREATESHIPRESP ---
// Retail: 0x06beef60 (RemoteServer), 0x06b5ba90 (RemoteClient)
unsigned int CServerRequestCreateShipRespPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Success, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ShipID, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bef080 (RemoteServer), 0x06b5bbb0 (RemoteClient)
unsigned int CServerRequestCreateShipRespPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Success, 1)) return MarshalError;
    if (!stream.Get(&ShipID, 4)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x2a ADJUSTATTITUDE ---
// The float is moved as a float on encode and as an integer on decode.
// Retail: 0x06bf21b0 (RemoteServer), 0x06b5e230 (RemoteClient)
unsigned int CServerAdjustAttitudePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&VibeHandle, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(Attitude)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bf22d0 (RemoteServer), 0x06b5e350 (RemoteClient)
unsigned int CServerAdjustAttitudePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&VibeHandle, 4)) return MarshalError;
    if (!stream.Get(&Attitude, 4)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x2d CREATECOUNTER ---

// Retail: 0x06be55d0 (RemoteServer), 0x06b4aab0 (RemoteClient)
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

// The quaternion and the three vectors are integer copies.
// Retail: 0x06bf1c40 (RemoteServer), 0x06b5dcc0 (RemoteClient)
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

// Retail: 0x06bf1f30 (RemoteServer), 0x06b5dfb0 (RemoteClient)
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

// Only Position and Orientation are written.
// Retail: 0x06be4f60 (RemoteServer), 0x06b4a460 (RemoteClient)
CServerCreateGuidedPacket::CServerCreateGuidedPacket() : CDAPacket(FLPACKET_SERVER_CREATEGUIDED) {
    Position = {0.0f, 0.0f, 0.0f};
    Orientation.w = 1.0f;
    Orientation.x = 0.0f;
    Orientation.y = 0.0f;
    Orientation.z = 0.0f;
}

// The small id is computed before its reservation; all four orientation bytes are
// quantized, x, y, z, w, after the Position commit and before the first of their one-byte
// reservations.
// Retail: 0x06bef7e0 (RemoteServer), 0x06b5c310 (RemoteClient)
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

// OwnerPlayer is zeroed before the first read (it is not sent). The four bytes are all
// read before any is expanded into x, y, z, w.
// Retail: 0x06befb10 (RemoteServer), 0x06b5c640 (RemoteClient)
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

// Retail: 0x06be5290 (RemoteServer), 0x06b4a790 (RemoteClient)
CServerSystemSwitchInPacket::CServerSystemSwitchInPacket() : CDAPacket(FLPACKET_SERVER_SYSTEM_SWITCH_IN) {
    Position = {0.0f, 0.0f, 0.0f};
    Orientation.w = 1.0f;
    Orientation.x = 0.0f;
    Orientation.y = 0.0f;
    Orientation.z = 0.0f;
}

// The vector and the quaternion are integer copies.
// Retail: 0x06bf08a0 (RemoteServer), 0x06b5d3d0 (RemoteClient)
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

// Retail: 0x06bf0a70 (RemoteServer), 0x06b5d5a0 (RemoteClient)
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

// MineID and Position = 0 as dwords.
// Retail: 0x06be56b0 (RemoteServer), 0x06b4ab90 (RemoteClient)
CServerExplodeAsteroidMinePacket::CServerExplodeAsteroidMinePacket()
    : CDAPacket(FLPACKET_SERVER_EXPLODEASTEROIDMINE) {
    MineID = 0;
    std::memset(&Position, 0, sizeof(Position));
}

// Position is an integer copy.
// Retail: 0x06bdb9a0 (RemoteServer), 0x06b42c90 (RemoteClient)
unsigned int CServerExplodeAsteroidMinePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&MineID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Position, 12)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bdbaf0 (RemoteServer), 0x06b42de0 (RemoteClient)
unsigned int CServerExplodeAsteroidMinePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&MineID, 4)) return MarshalError;
    if (!stream.Get(&Position, 12)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x38 ITEMTRACTORED ---

// Retail: 0x06be5010 (RemoteServer), 0x06b4a510 (RemoteClient)
CServerItemTractoredPacket::CServerItemTractoredPacket() : CDAPacket(FLPACKET_SERVER_ITEMTRACTORED) {
    LootID = 0;
    ShipID = 0;
    TractorEquipID = 0;
    UnitsTaken = 0;
}

// Retail: 0x06befe50 (RemoteServer), 0x06b5c980 (RemoteClient)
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

// Retail: 0x06beffd0 (RemoteServer), 0x06b5cb00 (RemoteClient)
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

// Retail: 0x06be4920 (RemoteServer), 0x06b49e60 (RemoteClient)
CServerSetAddItemPacket::CServerSetAddItemPacket() : CDAPacket(FLPACKET_SERVER_SETADDITEM) {
    HardpointSize = 0;
    Mission = 0;
    Hardpoint = nullptr;
}

// Retail: 0x06bee710 (RemoteServer), 0x06b3c800 (RemoteClient)
CServerSetAddItemPacket::~CServerSetAddItemPacket() {
    if (Hardpoint != nullptr) ::operator delete(Hardpoint);
}

// Retail: 0x06b3cd50
void CServerSetAddItemPacket::SetHardpoint(const char* source, unsigned int length) {
    if (length == 0 || source == nullptr) return;
    const unsigned int size = length + 1;
    Hardpoint = static_cast<char*>(::operator new(size, std::nothrow));
    std::memcpy(Hardpoint, source, size);
    HardpointSize = size;
}

// Health is moved as a float.
// Retail: 0x06bee740 (RemoteServer), 0x06b3c850 (RemoteClient)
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

// Health is moved as an integer here. The hardpoint block: RemoteClient's original checks
// cursor + size without moving the cursor (PACKET_DECODE_OVERRUN) and returns
// PACKET_NO_MEMORY on a failed allocation; RemoteServer's allocates with no prior check and
// no null test.
// Retail: 0x06bee9c0 (RemoteServer), 0x06b3cad0 (RemoteClient)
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
        // The original takes any 32-bit size (one block can fill StringAlloc's pool); here a
        // hardpoint block above RPC_HARDPOINT_MAX_SIZE fails.
        if (HardpointSize > RPC_HARDPOINT_MAX_SIZE) {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        // RemoteServer's original allocates with no prior check; here the room is tested first.
        if (!RPCWireFits(*this, HardpointSize)) MarshalError = PACKET_DECODE_OVERRUN;
        if (MarshalError != 0) return MarshalError;
        Hardpoint = static_cast<char*>(::operator new(HardpointSize, std::nothrow));
        if (Hardpoint == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(Hardpoint, HardpointSize)) return MarshalError;
        // StringAlloc (RemoteServer's receiver) runs strlen on the hardpoint; the original
        // stores the bytes without looking for a terminator. Here one whose last byte is not 0
        // fails.
        if (Hardpoint[HardpointSize - 1] != '\0') {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
    }
    return stream.Finish(outLength, false);
}

// --- 0x32 REQUESTSPACESCRIPT ---

// Retail: 0x06be64b0 (RemoteServer), 0x06b4b990 (RemoteClient)
CServerRequestSpaceScriptPacket::CServerRequestSpaceScriptPacket()
    : CDAPacket(FLPACKET_SERVER_REQUESTSPACESCRIPT) {
    ObjectID = 0;
    Position[0] = 0;
    Position[1] = 0;
    Position[2] = 0;
    Mode = 1;
    Name = nullptr;
    // The original leaves NameSize as the heap block held it, and SetName does not write it
    // for an empty name; Encode then sends that value and, when it is not 0, copies that many
    // bytes from the null Name. Here it starts at 0, the size of no name.
    NameSize = 0;
}

// Retail: 0x06b43ed0
CServerRequestSpaceScriptPacket::~CServerRequestSpaceScriptPacket() {
    if (Name != nullptr) ::operator delete(Name);
}

// Retail: 0x06b44240
void CServerRequestSpaceScriptPacket::SetName(const char* source, unsigned int length) {
    if (length == 0 || source == nullptr) return;
    if (Name != nullptr) ::operator delete(Name);
    const unsigned int size = length + 1;
    Name = static_cast<char*>(::operator new(size, std::nothrow));
    std::memcpy(Name, source, size);
    NameSize = size;
}

// Retail: 0x06bf4780 (RemoteServer), 0x06b43f20 (RemoteClient)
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

// RemoteServer's original copies the name into Name with no allocation at all; RemoteClient's
// checks the name block without moving the cursor (PACKET_DECODE_OVERRUN), frees the previous Name
// and allocates (null gives PACKET_NO_MEMORY). Here the name is skipped and Name stays null.
// Retail: 0x06bf48f0
unsigned int CServerRequestSpaceScriptPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, 4)) return MarshalError;
    if (!stream.Get(&NameSize, 4)) return MarshalError;
    if (NameSize != 0) {
        // RemoteServer's original copies the name to the packet's Name, which nothing
        // allocated, and faults. Here the read moves past the name's bytes when they lie inside
        // the block and leaves Name null: the request is handled as one without a name.
        if (!stream.Reserve(NameSize, PACKET_DECODE_OVERRUN)) return MarshalError;
        stream.CommitReadPointer(NameSize);
    }
    return stream.Finish(outLength, false);
}

// --- 0x33 SETMISSIONOBJECTIVESTATE ---

// Retail: 0x06bf3410 (RemoteServer), 0x06b5ebc0 (RemoteClient)
unsigned int CServerSetMissionObjectiveStatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&MissionID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ObjectiveIndex, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&State, 2)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bf3560 (RemoteServer), 0x06b5ed10 (RemoteClient)
unsigned int CServerSetMissionObjectiveStatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&MissionID, 4)) return MarshalError;
    if (!stream.Get(&ObjectiveIndex, 4)) return MarshalError;
    if (!stream.Get(&State, 2)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x34 REPLACEMISSIONOBJECTIVE ---

// Retail: 0x06be60e0 (RemoteServer), 0x06b4b5c0 (RemoteClient)
CServerReplaceMissionObjectivePacket::~CServerReplaceMissionObjectivePacket() {
    if (TextData != nullptr) ::operator delete(TextData);
}

// The block goes out even when TextSize is 0.
// Retail: 0x06bf3b70 (RemoteServer), 0x06b5f320 (RemoteClient)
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

// The original discards the block helper's status and stores 0 over MarshalError, so an
// overrunning block decodes as success. Here the helper's failure is returned.
// Retail: 0x06bf3cf0 (RemoteServer), 0x06b5f4a0 (RemoteClient)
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

// Retail: 0x06be63e0 (RemoteServer), 0x06b4b8c0 (RemoteClient)
CServerSetMissionObjectivesPacket::CServerSetMissionObjectivesPacket()
    : CDAPacket(FLPACKET_SERVER_SETMISSIONOBJECTIVES) {
    Count = 0;
}

// The records here; Description and Title free themselves.
// Retail: 0x06bdaad0 (RemoteServer), 0x06b44d20 (RemoteClient)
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

// Retail: 0x06b44e20
void CServerSetMissionObjectivesPacket::PushObjective(RPCServerMissionObjectiveRecord* record) {
    if (record == nullptr) return;
    Objectives.push_back(record);
    ++Count;
}

// Retail: 0x06bdac30
RPCServerMissionObjectiveRecord* CServerSetMissionObjectivesPacket::ObjectiveAt(
    unsigned int index) const {
    unsigned int at = 0;
    for (std::list<RPCServerMissionObjectiveRecord*>::const_iterator it = Objectives.begin();
         it != Objectives.end(); ++it, ++at) {
        if (at == index) return *it;
    }
    return nullptr;
}

// The records go out only when Count is non-zero; the loop then runs to the end of the
// list, not to Count, and reads each record without a null test.
// Retail: 0x06bdac60 (RemoteServer), 0x06b44ea0 (RemoteClient)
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

// RemoteClient's original returns PACKET_DECODE_OVERRUN when either text block helper
// fails; RemoteServer's ignores both results and stores 0 over MarshalError at the end. Here
// both return the failure. A null record is written through; the original leaks a record
// whose block fails, here it is linked first so the packet frees it. Count is not touched.
// Retail: 0x06bdafa0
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

// Retail: 0x06be70d0 (RemoteServer), 0x06b4c4d0 (RemoteClient)
CServerRepairObjectPacket::CServerRepairObjectPacket() : CDAPacket(FLPACKET_SERVER_REPAIROBJECT) {
    ObjectID = 0;
    EquipID = 0;
    Points = 0;
}

// Retail: 0x06bf7b50 (RemoteServer), 0x06b61970 (RemoteClient)
unsigned int CServerRepairObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&EquipID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Points, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bf7ca0 (RemoteServer), 0x06b61ac0 (RemoteClient)
unsigned int CServerRepairObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, 4)) return MarshalError;
    if (!stream.Get(&EquipID, 4)) return MarshalError;
    if (!stream.Get(&Points, 4)) return MarshalError;
    return stream.Finish(outLength, false);
}

// operator<<(unsigned) for the two ids, operator<<(int) for Points.
// Retail: 0x06bf7dd0 (RemoteServer), 0x06b61bf0 (RemoteClient)
void CServerRepairObjectPacket::Dump(std::ostream& out) const {
    out << "   Object ID  : " << ObjectID << "\n";
    out << "   Equip ID   : " << EquipID << "\n";
    out << "   Points     : " << Points << "\n";
}

// --- 0x28 CREATELOOT ---

// Retail: 0x06b44b40
void CServerCreateLootPacket::AddLoot(const RPCServerLootRecord& record) {
    Loot.push_back(record);
}

// The list size goes out as a byte; when that byte is zero no record is written, otherwise
// the walk covers the whole list. Each small id is computed before its reservation.
// Velocity and Orientation travel only in single player.
// Retail: 0x06bddfd0 (RemoteServer), 0x06b442a0 (RemoteClient)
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

// Per record a zeroed record is appended first, then the fields are read straight into the
// node, so a field failure leaves it in the list. Floats are integer copies.
// Retail: 0x06bde430 (RemoteServer), 0x06b44700 (RemoteClient)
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

// Retail: 0x06bddef0 (RemoteServer), 0x06b3f6c0 (RemoteClient)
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

// Retail: 0x06be5a50 (RemoteServer), 0x06b4af30 (RemoteClient)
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

// NameB and NameA free themselves.
// Retail: 0x06bdd4e0 (RemoteServer), 0x06b3ed00 (RemoteClient)
CServerSetReputationPacket::~CServerSetReputationPacket() {
    for (std::list< Reputation::Relation*>::iterator it = Relations.begin();
        it != Relations.end(); ++it) {
        if (*it != nullptr) ::operator delete(*it);
    }
    if (DisplayName != nullptr) ::operator delete(DisplayName);
    Relations.clear();
}

// Retail: 0x06b3f670
void CServerSetReputationPacket::SetDisplayName(const wchar_t* source, unsigned int length) {
    if (source == nullptr || length == 0) return;
    const unsigned int count = length + 1;
    DisplayName = static_cast<wchar_t*>(::operator new(count * 4, std::nothrow));
    std::memcpy(DisplayName, source, count * 2);
    DisplayNameLength = (int)count;
}

// Flags is rebuilt on every encode: Affiliation != -1 sets the low byte of
// MaskAffiliation; in single player a non-zero DisplayNameLength sets MaskDisplayName, a
// non-zero first dword of either flattened block sets MaskNames (both blocks are read
// without a null test, reproduced on purpose), and a non-zero list size sets
// MaskRelationsWord when it is above 0xff (signed compare), MaskRelationsByte otherwise.
// The relation count is the list size only in single player (0 otherwise). The presence
// tests use the low byte of each mask.
// Retail: 0x06bdd5e0 (RemoteServer), 0x06b3ee10 (RemoteClient)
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

// Affiliation is -1 when its bit is clear. In single player: the display name (signed byte
// length; RemoteClient's original checks the room before allocating, RemoteServer's
// allocates first; neither tests the allocation), the two FmtStr blocks (results
// discarded), then the relations (allocations not null-tested). Otherwise Attitude as an
// integer copy. 0 is stored over MarshalError at the end, so a failed block still decodes
// as success. Reproduced on purpose.
// Retail: 0x06bdda60 (RemoteServer), 0x06b3f290 (RemoteClient)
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
    // As in the original, SinglePlayer() is called a second time here.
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

// Both values through operator<<(unsigned).
// Retail: 0x06bddf70 (RemoteServer), 0x06b3f7c0 (RemoteClient)
void CServerSetReputationPacket::Dump(std::ostream& out) const {
    out << "   Target     : " << Target << "\n";
    out << "   Affiliation: " << Affiliation << "\n";
}

// --- 0x2b SETGROUPFEELINGS ---

// Retail: 0x06b43870
CServerSetGroupFeelingsPacket::~CServerSetGroupFeelingsPacket() {
    for (std::list< Reputation::Relation*>::iterator it = Relations.begin();
        it != Relations.end(); ++it) {
        if (*it != nullptr) ::operator delete(*it);
    }
    if (Name != nullptr) ::operator delete(Name);
    Relations.clear();
}

// Retail: 0x06b43920
void CServerSetGroupFeelingsPacket::SetName(const char* source, unsigned int size) {
    if (Name != nullptr) ::operator delete(Name);
    Name = static_cast<char*>(::operator new(size, std::nothrow));
    std::strncpy(Name, source, size);
    NameSize = size;
}

// No count is written (see the class comment); the relation walk runs only when the low
// word of the list size is non-zero and skips null entries.
// Retail: 0x06bdcfa0 (RemoteServer), 0x06b43960 (RemoteClient)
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

// The name: RemoteClient's original checks the room first and returns PACKET_NO_MEMORY on a
// failed allocation; RemoteServer's allocates first with no null test; here the room is
// tested first. Then a u16 count the encoder never writes (reproduced on purpose) and per
// relation an untested allocation (the original leaks it on a failure; here it is linked
// first).
// Retail: 0x06bdd150 (RemoteServer), 0x06b43b10 (RemoteClient)
unsigned int CServerSetGroupFeelingsPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&NameSize, 4)) return MarshalError;
    // The receiver copies NameSize bytes into the 16-byte name of ServerSetGroupFeelingsInfo
    // (strncpy into a stack field). Here a larger size fails.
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
        // Linked first (the original links it after both fields and leaks it on a failure).
        Relations.push_back(relation);
        if (!stream.Get(&relation->Feeling, 4)) return MarshalError;
        if (!stream.Get(&relation->GroupID, 4)) return MarshalError;
    }
    return stream.Finish(outLength, false);
}

// --- 0x2c CREATEMINE ---

// Retail: 0x06be5500 (RemoteServer), 0x06b4a9e0 (RemoteClient)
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

// The small id is computed before its reservation; the last three blocks (integer copies)
// go out only in single player.
// Retail: 0x06bf16c0 (RemoteServer), 0x06b5d740 (RemoteClient)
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

// OwnerPlayer is zeroed right before the end helper, on both single-player paths.
// Retail: 0x06bf19c0 (RemoteServer), 0x06b5da40 (RemoteClient)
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

// The equipment helper's non-zero result is returned as is.
// Retail: 0x06bda7f0 (RemoteServer), 0x06b454c0 (RemoteClient)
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

// Retail: 0x06bda920 (RemoteServer), 0x06b455f0 (RemoteClient)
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
