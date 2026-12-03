// The wire codecs of the server packet types 0x20..0x3f (the equipment-list members are in
// EquipmentCodecs.cpp). Compiled into both RemoteClient.dll and RemoteServer.dll. Declared
// in ServerChannelCodecs20To3F.h.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "ServerChannelCodecs.h"
#include "Common/Net.h" // IsMPServer (0x29 Encode)
#include <new>

// ===== SERVER 0x20..0x3f =====
// Bodies compiled into both DLLs; each RC/RS pair named below differs only in addresses.

// --- 0x27 REQUESTCREATESHIPRESP: RC 06b5ba90 / 06b5bbb0, RS 06beef60 / 06bef080 ---
unsigned int CServerRequestCreateShipRespPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_Success, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ShipID, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CServerRequestCreateShipRespPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_Success, 1)) return m_MarshalError;
    if (!stream.Get(&m_ShipID, 4)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x2a ADJUSTATTITUDE: RC 06b5e230 / 06b5e350, RS 06bf21b0 / 06bf22d0 ---
// The float goes through x87 on encode and an integer move on decode.
unsigned int CServerAdjustAttitudePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_VibeHandle, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_Attitude)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CServerAdjustAttitudePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_VibeHandle, 4)) return m_MarshalError;
    if (!stream.Get(&m_Attitude, 4)) return m_MarshalError;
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
    m_Position = {0.0f, 0.0f, 0.0f};
    m_Velocity = {0.0f, 0.0f, 0.0f};
    m_AngularVelocity = {0.0f, 0.0f, 0.0f};
}

// RC 06b5dcc0 / RS 06bf1c40. The quaternion and the three vectors are integer copies
// (06b39ec0 / 06b3a160).
unsigned int CServerCreateCounterPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ArchetypeNickname, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ObjID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_OwnerPlayer, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_OwnerID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Orientation, 16)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Position, 12)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Velocity, 12)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_AngularVelocity, 12)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5dfb0 / RS 06bf1f30.
unsigned int CServerCreateCounterPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ArchetypeNickname, 4)) return m_MarshalError;
    if (!stream.Get(&m_ObjID, 4)) return m_MarshalError;
    if (!stream.Get(&m_OwnerPlayer, 4)) return m_MarshalError;
    if (!stream.Get(&m_OwnerID, 4)) return m_MarshalError;
    if (!stream.Get(&m_SubObjID, 2)) return m_MarshalError;
    if (!stream.Get(&m_Orientation, 16)) return m_MarshalError;
    if (!stream.Get(&m_Position, 12)) return m_MarshalError;
    if (!stream.Get(&m_Velocity, 12)) return m_MarshalError;
    if (!stream.Get(&m_AngularVelocity, 12)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x37 CREATEGUIDED ---
static_assert(sizeof(CServerCreateGuidedPacket) == 0x58, "CREATEGUIDED is operator new(0x58)");

// RC 06b4a460 / RS 06be4f60: only m_Position and m_Orientation are written.
CServerCreateGuidedPacket::CServerCreateGuidedPacket() : CDAPacket(FLPACKET_SERVER_CREATEGUIDED) {
    m_Position = {0.0f, 0.0f, 0.0f};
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned short smallID = Archetype::LargeIDToSmallID(m_ArchetypeNickname);
    if (!stream.Put(&smallID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_OwnerID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TargetID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TargetSubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ObjID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Position, 12)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char x = RPCServerQuantize127(&m_Orientation.x);
    const unsigned char y = RPCServerQuantize127(&m_Orientation.y);
    const unsigned char z = RPCServerQuantize127(&m_Orientation.z);
    const unsigned char w = RPCServerQuantize127(&m_Orientation.w);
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
    m_OwnerPlayer = 0;
    unsigned short smallID;
    if (!stream.Get(&smallID, 2)) return m_MarshalError;
    m_ArchetypeNickname = Archetype::SmallIDToLargeID(smallID);
    if (!stream.Get(&m_OwnerID, 4)) return m_MarshalError;
    if (!stream.Get(&m_SubObjID, 2)) return m_MarshalError;
    if (!stream.Get(&m_TargetID, 4)) return m_MarshalError;
    if (!stream.Get(&m_TargetSubObjID, 2)) return m_MarshalError;
    if (!stream.Get(&m_ObjID, 4)) return m_MarshalError;
    if (!stream.Get(&m_Position, 12)) return m_MarshalError;
    unsigned char x;
    unsigned char y;
    unsigned char z;
    unsigned char w;
    if (!stream.Get(&x, 1)) return m_MarshalError;
    if (!stream.Get(&y, 1)) return m_MarshalError;
    if (!stream.Get(&z, 1)) return m_MarshalError;
    if (!stream.Get(&w, 1)) return m_MarshalError;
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
    m_Position = {0.0f, 0.0f, 0.0f};
    m_Orientation.w = 1.0f;
    m_Orientation.x = 0.0f;
    m_Orientation.y = 0.0f;
    m_Orientation.z = 0.0f;
}

// RC 06b5d3d0 / RS 06bf08a0. Vector/quaternion are integer copies (06b3a160 / 06b39ec0).
unsigned int CServerSystemSwitchInPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ShipID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_JumpObjTypeBits, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Position, 12)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Orientation, 16)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5d5a0 / RS 06bf0a70.
unsigned int CServerSystemSwitchInPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ShipID, 4)) return m_MarshalError;
    if (!stream.Get(&m_JumpObjTypeBits, 4)) return m_MarshalError;
    if (!stream.Get(&m_Position, 12)) return m_MarshalError;
    if (!stream.Get(&m_Orientation, 16)) return m_MarshalError;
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_MineID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Position, 12)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b42de0 / RS 06bdbaf0.
unsigned int CServerExplodeAsteroidMinePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_MineID, 4)) return m_MarshalError;
    if (!stream.Get(&m_Position, 12)) return m_MarshalError;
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_LootID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ShipID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TractorEquipID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_UnitsTaken, 2)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5cb00 / RS 06beffd0.
unsigned int CServerItemTractoredPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_LootID, 4)) return m_MarshalError;
    if (!stream.Get(&m_ShipID, 4)) return m_MarshalError;
    if (!stream.Get(&m_TractorEquipID, 2)) return m_MarshalError;
    if (!stream.Get(&m_UnitsTaken, 2)) return m_MarshalError;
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
    const unsigned int size = length + 1;
    m_Hardpoint = static_cast<char*>(::operator new(size, std::nothrow));
    std::memcpy(m_Hardpoint, source, size);
    m_HardpointSize = size;
}

// RC 06b3c850 / RS 06bee740. m_Health goes through x87.
unsigned int CServerSetAddItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ArchID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Count, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_Health)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Equipped, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Mission, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_AddResult, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_HardpointSize, 4)) return PACKET_ENCODE_OVERFLOW;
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
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ArchID, 4)) return m_MarshalError;
    if (!stream.Get(&m_ID, 4)) return m_MarshalError;
    if (!stream.Get(&m_Count, 4)) return m_MarshalError;
    if (!stream.Get(&m_Health, 4)) return m_MarshalError;
    if (!stream.Get(&m_Equipped, 1)) return m_MarshalError;
    if (!stream.Get(&m_Mission, 1)) return m_MarshalError;
    if (!stream.Get(&m_AddResult, 4)) return m_MarshalError;
    if (!stream.Get(&m_HardpointSize, 4)) return m_MarshalError;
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
    const unsigned int size = length + 1;
    m_Name = static_cast<char*>(::operator new(size, std::nothrow));
    std::memcpy(m_Name, source, size);
    m_NameSize = size;
}

// RC 06b43f20 / RS 06bf4780.
unsigned int CServerRequestSpaceScriptPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_NameSize, 4)) return PACKET_ENCODE_OVERFLOW;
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
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
    if (!stream.Get(&m_NameSize, 4)) return m_MarshalError;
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_MissionID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ObjectiveIndex, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_State, 2)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5ed10 / RS 06bf3560.
unsigned int CServerSetMissionObjectiveStatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_MissionID, 4)) return m_MarshalError;
    if (!stream.Get(&m_ObjectiveIndex, 4)) return m_MarshalError;
    if (!stream.Get(&m_State, 2)) return m_MarshalError;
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_MissionID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ObjectiveIndex, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TextSize, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_TextData, m_TextSize)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5f4a0 / RS 06bf3cf0: the block helper's status is discarded and 0 is stored over
// m_MarshalError (RS 06bf3d9a), so an overrunning block decodes as success. The port returns
// the helper's failure.
unsigned int CServerReplaceMissionObjectivePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_MissionID, 4)) return m_MarshalError;
    if (!stream.Get(&m_ObjectiveIndex, 4)) return m_MarshalError;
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_MissionID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Count, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_MissionType, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TextA.size, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_TextA.data, m_TextA.size)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TextB.size, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_TextB.data, m_TextB.size)) return PACKET_ENCODE_OVERFLOW;
    if (m_Count != 0) {
        for (std::list<RPCServerMissionObjectiveRecord*>::const_iterator it = m_Objectives.begin();
             it != m_Objectives.end(); ++it) {
            const RPCServerMissionObjectiveRecord* record = *it;
            if (!stream.Put(&record->state, 1)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->size, 4)) return PACKET_ENCODE_OVERFLOW;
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
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_MissionID, 4)) return m_MarshalError;
    if (!stream.Get(&m_Count, 4)) return m_MarshalError;
    if (!stream.Get(&m_MissionType, 4)) return m_MarshalError;
    if (RPCWireDecodeOwnedBlock(*this, stream, m_TextA.size, m_TextA.data) != 0) return PACKET_DECODE_OVERRUN;
    if (RPCWireDecodeOwnedBlock(*this, stream, m_TextB.size, m_TextB.data) != 0) return PACKET_DECODE_OVERRUN;
    for (unsigned int index = 0; index < m_Count; ++index) {
        RPCServerMissionObjectiveRecord* record = static_cast<RPCServerMissionObjectiveRecord*>(
            ::operator new(sizeof(RPCServerMissionObjectiveRecord), std::nothrow));
        if (record != nullptr) {
            record->size = 0;
            record->data = nullptr;
        }
        m_Objectives.push_back(record);
        if (!stream.Get(&record->state, 1)) return m_MarshalError;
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_EquipID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Points, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b61ac0 / RS 06bf7ca0.
unsigned int CServerRepairObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
    if (!stream.Get(&m_EquipID, 4)) return m_MarshalError;
    if (!stream.Get(&m_Points, 4)) return m_MarshalError;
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_OwnerID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Kind, 1)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char count = (unsigned char)m_Loot.size();
    if (!stream.Put(&count, 1)) return PACKET_ENCODE_OVERFLOW;
    if (count != 0) {
        for (std::list<RPCServerLootRecord>::const_iterator it = m_Loot.begin();
            it != m_Loot.end(); ++it) {
            const RPCServerLootRecord& record = *it;
            if (!stream.Put(&record.lootID, 4)) return PACKET_ENCODE_OVERFLOW;
            const unsigned short contentsID = Archetype::LargeIDToSmallID(record.contentsNickname);
            if (!stream.Put(&contentsID, 2)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.PutFloat(record.contentsHitPts)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.units, 2)) return PACKET_ENCODE_OVERFLOW;
            const unsigned short containerID = Archetype::LargeIDToSmallID(record.containerNickname);
            if (!stream.Put(&containerID, 2)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.PutFloat(record.hitPts)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.nameOverride, 4)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.position, 12)) return PACKET_ENCODE_OVERFLOW;
            if (SinglePlayer()) {
                if (!stream.Put(&record.velocity, 12)) return PACKET_ENCODE_OVERFLOW;
                if (!stream.Put(&record.orientation, 16)) return PACKET_ENCODE_OVERFLOW;
            }
            if (!stream.Put(&record.markedBy, 1)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.temporary, 1)) return PACKET_ENCODE_OVERFLOW;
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
    if (!stream.Get(&m_OwnerID, 4)) return m_MarshalError;
    if (!stream.Get(&m_Kind, 1)) return m_MarshalError;
    unsigned char count;
    if (!stream.Get(&count, 1)) return m_MarshalError;
    for (unsigned char index = 0; index < count; ++index) {
        RPCServerLootRecord fresh;
        fresh.lootID = 0;
        fresh.contentsNickname = 0;
        fresh.contentsHitPts = 0.0f;
        fresh.units = 0;
        fresh.containerNickname = 0;
        fresh.hitPts = 0.0f;
        fresh.nameOverride = 0;
        std::memset(&fresh.position, 0, sizeof(fresh.position));
        std::memset(&fresh.velocity, 0, sizeof(fresh.velocity));
        fresh.orientation.w = 1.0f;
        fresh.orientation.x = 0.0f;
        fresh.orientation.y = 0.0f;
        fresh.orientation.z = 0.0f;
        fresh.markedBy = 0;
        fresh.temporary = 0;
        m_Loot.push_back(fresh);
        RPCServerLootRecord& record = m_Loot.back();
        if (!stream.Get(&record.lootID, 4)) return m_MarshalError;
        unsigned short contentsID;
        if (!stream.Get(&contentsID, 2)) return m_MarshalError;
        record.contentsNickname = Archetype::SmallIDToLargeID(contentsID);
        if (!stream.Get(&record.contentsHitPts, 4)) return m_MarshalError;
        if (!stream.Get(&record.units, 2)) return m_MarshalError;
        unsigned short containerID;
        if (!stream.Get(&containerID, 2)) return m_MarshalError;
        record.containerNickname = Archetype::SmallIDToLargeID(containerID);
        if (!stream.Get(&record.hitPts, 4)) return m_MarshalError;
        if (!stream.Get(&record.nameOverride, 4)) return m_MarshalError;
        if (!stream.Get(&record.position, 12)) return m_MarshalError;
        if (SinglePlayer()) {
            if (!stream.Get(&record.velocity, 12)) return m_MarshalError;
            if (!stream.Get(&record.orientation, 16)) return m_MarshalError;
        }
        if (!stream.Get(&record.markedBy, 1)) return m_MarshalError;
        if (!stream.Get(&record.temporary, 1)) return m_MarshalError;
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
        std::memcpy(&copy->feeling, &from->feeling, sizeof(copy->feeling));
        copy->groupID = from->groupID;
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
    m_Affiliation = NO_AFFILIATION;
    m_DisplayNameLength = 0;
    m_DisplayName = nullptr;
}

// RC 06b3ed00 / RS 06bdd4e0; m_NameB and m_NameA free themselves.
CServerSetReputationPacket::~CServerSetReputationPacket() {
    for (std::list< Reputation::Relation*>::iterator it = m_Relations.begin();
        it != m_Relations.end(); ++it) {
        if (*it != nullptr) ::operator delete(*it);
    }
    if (m_DisplayName != nullptr) ::operator delete(m_DisplayName);
    m_Relations.clear();
}

// RC 06b3f670.
void CServerSetReputationPacket::SetDisplayName(const wchar_t* source, unsigned int length) {
    if (source == nullptr || length == 0) return;
    const unsigned int count = length + 1;
    m_DisplayName = static_cast<wchar_t*>(::operator new(count * 4, std::nothrow));
    std::memcpy(m_DisplayName, source, count * 2);
    m_DisplayNameLength = (int)count;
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    unsigned int relationCount = 0;
    m_Flags = 0;
    if (m_Affiliation != NO_AFFILIATION) {
        m_Flags = (unsigned char)m_MaskAffiliation;
    }
    if (SinglePlayer()) {
        if (m_DisplayNameLength != 0) {
            m_Flags = (unsigned char)(m_Flags | (unsigned char)m_MaskDisplayName);
        }
        unsigned int firstA;
        unsigned int firstB;
        std::memcpy(&firstA, m_NameA.data, sizeof(firstA));
        bool names = firstA != 0;
        if (!names) {
            std::memcpy(&firstB, m_NameB.data, sizeof(firstB));
            names = firstB != 0;
        }
        if (names) {
            m_Flags = (unsigned char)(m_Flags | (unsigned char)m_MaskNames);
        }
        relationCount = (unsigned int)m_Relations.size();
        if (relationCount != 0) {
            if ((int)relationCount > 0xff) {
                m_Flags = (unsigned char)(m_Flags | (unsigned char)m_MaskRelationsWord);
            } else {
                m_Flags = (unsigned char)(m_Flags | (unsigned char)m_MaskRelationsByte);
            }
        }
    }
    if (!stream.Put(&m_Flags, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Target, 4)) return PACKET_ENCODE_OVERFLOW;
    if (((unsigned char)m_MaskAffiliation & m_Flags) != 0) {
        if (!stream.Put(&m_Affiliation, 4)) return PACKET_ENCODE_OVERFLOW;
    }
    if (((unsigned char)m_MaskDisplayName & m_Flags) != 0) {
        const unsigned char length = (unsigned char)m_DisplayNameLength;
        if (!stream.Put(&length, 1)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(m_DisplayName, (unsigned int)m_DisplayNameLength << 1)) {
            return PACKET_ENCODE_OVERFLOW;
        }
    }
    if (((unsigned char)m_MaskNames & m_Flags) != 0) {
        if (!stream.Put(&m_NameA.size, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(m_NameA.data, m_NameA.size)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_NameB.size, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(m_NameB.data, m_NameB.size)) return PACKET_ENCODE_OVERFLOW;
    }
    if (IsMPServer()) {
        if (!stream.PutFloat(m_Attitude)) return PACKET_ENCODE_OVERFLOW;
    } else if (relationCount != 0) {
        if (((unsigned char)m_MaskRelationsWord & m_Flags) != 0) {
            const unsigned short count = (unsigned short)relationCount;
            if (!stream.Put(&count, 2)) return PACKET_ENCODE_OVERFLOW;
        } else {
            const unsigned char count = (unsigned char)relationCount;
            if (!stream.Put(&count, 1)) return PACKET_ENCODE_OVERFLOW;
        }
        for (std::list< Reputation::Relation*>::const_iterator it = m_Relations.begin();
            it != m_Relations.end(); ++it) {
            const Reputation::Relation* relation = *it;
            if (!stream.PutFloat(relation->feeling)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&relation->groupID, 4)) return PACKET_ENCODE_OVERFLOW;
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
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_Flags, 1)) return m_MarshalError;
    if (!stream.Get(&m_Target, 4)) return m_MarshalError;
    if (((unsigned char)m_MaskAffiliation & m_Flags) != 0) {
        if (!stream.Get(&m_Affiliation, 4)) return m_MarshalError;
    } else {
        m_Affiliation = NO_AFFILIATION;
    }
    if (SinglePlayer()) {
        if (((unsigned char)m_MaskDisplayName & m_Flags) != 0) {
            signed char length;
            if (!stream.Get(&length, 1)) return m_MarshalError;
            m_DisplayNameLength = (int)length;
            if (m_MarshalCursor + ((unsigned int)m_DisplayNameLength << 1) > m_MarshalLimit) {
                m_MarshalError = PACKET_DECODE_OVERRUN;
            }
            if (m_MarshalError != 0) return m_MarshalError;
            m_DisplayName = static_cast<wchar_t*>(::operator new(
                (unsigned int)m_DisplayNameLength * 4 + 4u, std::nothrow));
            if (!stream.Get(m_DisplayName, (unsigned int)m_DisplayNameLength << 1)) {
                return m_MarshalError;
            }
            m_DisplayName[m_DisplayNameLength] = 0;
        } else {
            m_DisplayNameLength = 0;
        }
        if (((unsigned char)m_MaskNames & m_Flags) != 0) {
            RPCWireDecodeOwnedBlock(*this, stream, m_NameA.size, m_NameA.data);
            RPCWireDecodeOwnedBlock(*this, stream, m_NameB.size, m_NameB.data);
        }
    }
    // Retail calls SinglePlayer() a second time here (RC 06b3f466, RS 06bddc14).
    if (SinglePlayer()) {
        const unsigned int present = (unsigned int)m_Flags;
        if ((present & (m_MaskRelationsByte | m_MaskRelationsWord)) != 0) {
            unsigned int count;
            if ((present & m_MaskRelationsWord) != 0) {
                unsigned short word;
                if (!stream.Get(&word, 2)) return m_MarshalError;
                count = word;
            } else {
                unsigned char byte;
                if (!stream.Get(&byte, 1)) return m_MarshalError;
                count = byte;
            }
            for (unsigned int index = 0; index < count; ++index) {
                Reputation::Relation* relation = static_cast< Reputation::Relation*>(
                    ::operator new(sizeof(Reputation::Relation), std::nothrow));
                if (!stream.Get(&relation->feeling, 4)) return m_MarshalError;
                if (!stream.Get(&relation->groupID, 4)) return m_MarshalError;
                m_Relations.push_back(relation);
            }
        }
    } else {
        if (!stream.Get(&m_Attitude, 4)) return m_MarshalError;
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
    for (std::list< Reputation::Relation*>::iterator it = m_Relations.begin();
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_NameSize, 4)) return PACKET_ENCODE_OVERFLOW;
    if (m_NameSize > 0) {                                                // unsigned
        if (!stream.PutBlock(m_Name, m_NameSize)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((unsigned short)m_Relations.size() > 0) {
        for (std::list< Reputation::Relation*>::const_iterator it = m_Relations.begin();
            it != m_Relations.end(); ++it) {
            const Reputation::Relation* relation = *it;
            if (relation == nullptr) continue;
            if (!stream.PutFloat(relation->feeling)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&relation->groupID, 4)) return PACKET_ENCODE_OVERFLOW;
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
    if (!stream.Get(&m_NameSize, 4)) return m_MarshalError;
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
    if (!stream.Get(&count, 2)) return m_MarshalError;
    for (unsigned short index = 0; index < count; ++index) {
        Reputation::Relation* relation = static_cast< Reputation::Relation*>(
            ::operator new(sizeof(Reputation::Relation), std::nothrow));
        // Linked first (retail links it after both fields and leaks it on a failure).
        m_Relations.push_back(relation);
        if (!stream.Get(&relation->feeling, 4)) return m_MarshalError;
        if (!stream.Get(&relation->groupID, 4)) return m_MarshalError;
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
    m_Position = {0.0f, 0.0f, 0.0f};
    m_Velocity = {0.0f, 0.0f, 0.0f};
    m_AngularVelocity = {0.0f, 0.0f, 0.0f};
    m_OwnerPlayer = 0;
}

// RC 06b5d740 / RS 06bf16c0. The small id is computed before its reservation; the last three
// blocks (integer copies) go out only in single player.
unsigned int CServerCreateMinePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjID, 4)) return PACKET_ENCODE_OVERFLOW;
    const unsigned short smallID = Archetype::LargeIDToSmallID(m_ArchetypeNickname);
    if (!stream.Put(&smallID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_OwnerID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Position, 12)) return PACKET_ENCODE_OVERFLOW;
    if (SinglePlayer()) {
        if (!stream.Put(&m_Orientation, 16)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_Velocity, 12)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_AngularVelocity, 12)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5da40 / RS 06bf19c0. m_OwnerPlayer (+0x44) is zeroed right before the end helper, on
// both single-player paths.
unsigned int CServerCreateMinePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjID, 4)) return m_MarshalError;
    unsigned short smallID;
    if (!stream.Get(&smallID, 2)) return m_MarshalError;
    m_ArchetypeNickname = Archetype::SmallIDToLargeID(smallID);
    if (!stream.Get(&m_OwnerID, 4)) return m_MarshalError;
    if (!stream.Get(&m_SubObjID, 2)) return m_MarshalError;
    if (!stream.Get(&m_Position, 12)) return m_MarshalError;
    if (SinglePlayer()) {
        if (!stream.Get(&m_Orientation, 16)) return m_MarshalError;
        if (!stream.Get(&m_Velocity, 12)) return m_MarshalError;
        if (!stream.Get(&m_AngularVelocity, 12)) return m_MarshalError;
    }
    m_OwnerPlayer = 0;
    return stream.Finish(outLength, false);
}

// --- 0x3d REMOTEOBJECTCARGOUPDATE ---

// RC 06b454c0 / RS 06bda7f0. The equipment helper's non-zero result is returned as is.
unsigned int CServerRemoteObjectCargoUpdatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Flag, 1)) return PACKET_ENCODE_OVERFLOW;
    const unsigned int result = EncodeEquipment(stream);
    if (result != 0) return result;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b455f0 / RS 06bda920.
unsigned int CServerRemoteObjectCargoUpdatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
    if (!stream.Get(&m_Flag, 1)) return m_MarshalError;
    const unsigned int result = DecodeEquipment(stream);
    if (result != 0) return result;
    return stream.Finish(outLength, false);
}

// ===== end SERVER 0x20..0x3f =====
