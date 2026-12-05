// The wire codecs of the server packet types 0x40..0x5b. Compiled into both RemoteClient.dll
// and RemoteServer.dll. Declared in ServerChannelCodecs40To5B.h.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "ServerChannelCodecs.h"
#include "ServerChannelCodecs40To5B.h"
#include "Common/PubTypes.h" // GOTO_KIND_NONE
#include <cstdlib>
#include <cwchar>
#include <new>
#include <string>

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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_SourceID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_FuseID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_SubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_AtT)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_Lifetime)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Lit, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b62440 / RS 06bf8620: the floats are integer moves here.
unsigned int CServerBurnFusePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_SourceID, 4)) return m_MarshalError;
    if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
    if (!stream.Get(&m_FuseID, 4)) return m_MarshalError;
    if (!stream.Get(&m_SubObjID, 2)) return m_MarshalError;
    if (!stream.Get(&m_AtT, 4)) return m_MarshalError;
    if (!stream.Get(&m_Lifetime, 4)) return m_MarshalError;
    if (!stream.Get(&m_Lit, 1)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x44 REQUEST_RETURNED ---
// RC 06b5a540 / RS 06bf2a20: 7 body bytes, no padding byte.
unsigned int CServerRequestReturnedPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_RequestType, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Response, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_DockPort, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5a6b0 / RS 06bf2b90.
unsigned int CServerRequestReturnedPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
    if (!stream.Get(&m_RequestType, 1)) return m_MarshalError;
    if (!stream.Get(&m_Response, 1)) return m_MarshalError;
    if (!stream.Get(&m_DockPort, 1)) return m_MarshalError;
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_Type, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TextSize, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_TextData, m_TextSize)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5fde0 / RS 06bf4630.
unsigned int CServerSetMissionMessagePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_Type, 4)) return m_MarshalError;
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_MarkType, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5ef60 / RS 06bf37b0.
unsigned int CServerMarkObjPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
    if (!stream.Get(&m_MarkType, 1)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x47 CFGINTERFACENOTIFICATION ---
// RC 06b5f070 / RS 06bf38c0: the byte travels between the two dwords.
unsigned int CServerCfgInterfaceNotificationPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_NotifType, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Enable, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Param, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5f1c0 / RS 06bf3a10.
unsigned int CServerCfgInterfaceNotificationPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_NotifType, 4)) return m_MarshalError;
    if (!stream.Get(&m_Enable, 1)) return m_MarshalError;
    if (!stream.Get(&m_Param, 4)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x4a SETGUIDEDTARGET ---
// RC 06b62ee0 / RS 06bf90c0.
unsigned int CServerSetGuidedTargetPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_GuidedID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TargetID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TargetSubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b63030 / RS 06bf9210.
unsigned int CServerSetGuidedTargetPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_GuidedID, 4)) return m_MarshalError;
    if (!stream.Get(&m_TargetID, 4)) return m_MarshalError;
    if (!stream.Get(&m_TargetSubObjID, 2)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x4b SET_CAMERA ---
// RC ctor 06b4b6c0 / RS 06be61e0: +0x20..+0x28 = 0, +0x2c = 1.0f, +0x30..+0x38 = 0.
CServerSetCameraPacket::CServerSetCameraPacket() : CDAPacket(FLPACKET_SERVER_SET_CAMERA) {
    m_Position = {0.0f, 0.0f, 0.0f};
    m_Orientation.w = 1.0f;
    m_Orientation.x = 0.0f;
    m_Orientation.y = 0.0f;
    m_Orientation.z = 0.0f;
}

// RC 06b5f7b0 / RS 06bf4000: m_Position and m_Orientation through the integer copiers 06b3a160 /
// 06b39ec0, the two floats through x87.
unsigned int CServerSetCameraPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_Position, 12)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Orientation, 16)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_Fov)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_Aspect)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5f990 / RS 06bf41e0: all integer copies.
unsigned int CServerSetCameraPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_Position, 12)) return m_MarshalError;
    if (!stream.Get(&m_Orientation, 16)) return m_MarshalError;
    if (!stream.Get(&m_Fov, 4)) return m_MarshalError;
    if (!stream.Get(&m_Aspect, 4)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x51 USE_ITEM ---
// RC 06b63850 / RS 06bf9a00.
unsigned int CServerUseItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_EquipID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Count, 2)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b639a0 / RS 06bf9b50.
unsigned int CServerUseItemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
    if (!stream.Get(&m_EquipID, 2)) return m_MarshalError;
    if (!stream.Get(&m_Count, 2)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x53 FORMATION_UPDATE ---
// RC ctor 06b4d010 / RS 06be7c30: all four dwords zero.
CServerFormationUpdatePacket::CServerFormationUpdatePacket()
    : CDAPacket(FLPACKET_SERVER_FORMATION_UPDATE), m_LeaderID(0) {
    m_Offset = {0.0f, 0.0f, 0.0f};
}

// RC 06b63d60 / RS 06bfa330: m_Offset through the integer copier 06b3a160.
unsigned int CServerFormationUpdatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_LeaderID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Offset, 12)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b63eb0 / RS 06bfa480.
unsigned int CServerFormationUpdatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_LeaderID, 4)) return m_MarshalError;
    if (!stream.Get(&m_Offset, 12)) return m_MarshalError;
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ArchID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_EquipID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Count, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_Status)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Mission, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b64210 / RS 06bfb690.
unsigned int CServerObjectCargoUpdatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
    if (!stream.Get(&m_ArchID, 4)) return m_MarshalError;
    if (!stream.Get(&m_EquipID, 2)) return m_MarshalError;
    if (!stream.Get(&m_Count, 2)) return m_MarshalError;
    if (!stream.Get(&m_Status, 4)) return m_MarshalError;
    if (!stream.Get(&m_Mission, 1)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x57 SET_MUSIC ---
// RC 06b645b0 / RS 06bfba30. The float goes through x87.
unsigned int CServerSetMusicPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_SpaceMusic, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_DangerMusic, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_BattleMusic, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_OverrideMusic, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_NoLoop, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(m_Fade)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b64780 / RS 06bfbc00.
unsigned int CServerSetMusicPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_SpaceMusic, 4)) return m_MarshalError;
    if (!stream.Get(&m_DangerMusic, 4)) return m_MarshalError;
    if (!stream.Get(&m_BattleMusic, 4)) return m_MarshalError;
    if (!stream.Get(&m_OverrideMusic, 4)) return m_MarshalError;
    if (!stream.Get(&m_NoLoop, 1)) return m_MarshalError;
    if (!stream.Get(&m_Fade, 4)) return m_MarshalError;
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_Size, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Kind, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(m_Data, m_Size)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b430e0: the body is checked without committing (0x17); a failed allocation returns 5.
// RS 06bdbdf0: no prior check in retail and no null test. A block already held is overwritten.
unsigned int CServerLoadHintPacket::Decode(const unsigned char* buffer,
    unsigned int inSize, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), inSize);
    if (!stream.Get(&m_Size, 4)) return m_MarshalError;
    if (!stream.Get(&m_Kind, 4)) return m_MarshalError;
    if (!RPCWireFits(*this, m_Size)) m_MarshalError = PACKET_DECODE_OVERRUN;
    if (m_MarshalError != 0) return m_MarshalError;
    m_Data = static_cast<unsigned char*>(::operator new(m_Size, std::nothrow));
    if (m_Data == nullptr) return PACKET_NO_MEMORY;
    if (!stream.Get(m_Data, m_Size)) return m_MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x4e SETDIRECTIVE ---

// Helpers local to this file.
namespace
{
    // The field-wise copy of PayloadServerSetDirective that retail repeats in four places: its
    // operator= (RC 06b43710 / RS 06bdc400), the sender 06b35f40, and the decoders 06b434d0 /
    // 06bdc1c0. Every field from +0x00 to +0x90 by integer moves; the padding bytes +0x09..+0x0b
    // and +0x91..+0x93 are never written.
    void RPCServerCopyDirectiveFields(void* destination, const void* source) {
        unsigned char* dst = static_cast<unsigned char*>(destination);
        const unsigned char* src = static_cast<const unsigned char*>(source);
        std::memcpy(dst, src, 0x09);
        std::memcpy(dst + 0x0c, src + 0x0c, 0x85);
    }
} // namespace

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
    m_Directive.followOffset = {0.0f, 0.0f, 0.0f};
    m_Directive.followEngageRange = 0.0f;
    m_Directive.gotoMode = GOTO_KIND_NONE;
    m_Directive.gotoDestination = {0.0f, 0.0f, 0.0f};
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Reserve(0x94, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    unsigned char* cached = MarshalBuffer();
    RPCServerCopyDirectiveFields(cached, &m_Directive);
    SetMarshalBuffer(cached + 0x94);
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b434d0 / RS 06bdc1c0 (identical): one 0x94-byte reservation and the field copy.
unsigned int CServerSetDirectivePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Reserve(0x94, PACKET_DECODE_OVERRUN)) return m_MarshalError;
    RPCServerCopyDirectiveFields(&m_Directive, MarshalBuffer());
    stream.CommitReadPointer(0x94);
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_Kind, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_PlayerID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_AlreadyPresent, 1)) return PACKET_ENCODE_OVERFLOW;
    unsigned char count = 0;
    if (m_Name != nullptr) {
        count = (unsigned char)(std::wcslen(m_Name) + 1);
    }
    if (!stream.Put(&count, 1)) return PACKET_ENCODE_OVERFLOW;
    if (count != 0) {
        if (!stream.PutBlock(m_Name, (unsigned int)count * 2)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b46900 / RS 06bfa180. A zero count leaves m_Name as it was. RC checks the body without
// committing (0x17) before malloc; RS has no prior check in retail. No null test of malloc's
// result, and a m_Name already held is overwritten, not freed.
unsigned int CServerPlayerListPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_Kind, 4)) return m_MarshalError;
    if (!stream.Get(&m_PlayerID, 4)) return m_MarshalError;
    if (!stream.Get(&m_AlreadyPresent, 1)) return m_MarshalError;
    unsigned char count = 0;
    if (!stream.Get(&count, 1)) return m_MarshalError;
    if (count != 0) {
        const unsigned int bytes = (unsigned int)count * 2;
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned int result = RPCWireEncodeCollisionGroups(stream, m_Groups);
    if (result != 0) return result;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b62bf0 / RS 06bf8dd0; payload helper RC 06b3a230 / RS 06bda590, whose nonzero return is
// returned as is.
unsigned int CServerSetCollisionGroupsPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    const unsigned int result = RPCWireDecodeCollisionGroups(*this, stream, m_Groups);
    if (result != 0) return result;
    return stream.Finish(outLength, false);
}

// --- 0x4f SENDCOMM ---

// Helpers local to this file.
namespace
{
    // The one-byte quantizer of +0x70: float * float 0.1f (RC 06b6e944 / RS 06c0e278) * double
    // 255.0 (RC 06b6e390 / RS 06c0e270), truncating _ftol, low byte. Its inverse: the byte
    // zero-extended * double 2/51 (RC 06b6e948 / RS 06c0e280, 3fa41414'14141414).
    const float RPC_SERVER_SEND_COMM_TENTH = 0.1f;
    const double RPC_SERVER_SEND_COMM_SCALE_255 = 255.0;
    const double RPC_SERVER_SEND_COMM_EXPAND = 2.0 / 51.0;

    // Both products stay in the x87 register (at a 24-bit precision control the first is rounded
    // by the FMUL itself, as in retail).
    unsigned char RPCServerSendCommQuantize(const float* value) {
        return (unsigned char)(__int64)(
            (double)(*value) * RPC_SERVER_SEND_COMM_TENTH * RPC_SERVER_SEND_COMM_SCALE_255);
    }

    void RPCServerSendCommExpand(unsigned char encoded, float* value) {
        const int widened = (int)encoded;
        *value = static_cast<float>(widened * RPC_SERVER_SEND_COMM_EXPAND);
    }
} // namespace

// RC 06b4cd10 / RS 06be7910.
CServerSendCommPacket::CServerSendCommPacket()
    : CDAPacket(FLPACKET_SERVER_SENDCOMM), m_TextIDs(nullptr), m_ReceiverIsOwnShip(1) {
    m_Body.m_PartIDs[0] = 0;
    m_Body.m_PartIDs[1] = 0;
    m_Body.m_PartIDs[2] = 0;
    m_Body.m_PartIDs[3] = 0;
    m_Body.m_AccessoryCount = 0;
}

// RC 06b4cd70 / RS 06be7970.
CServerSendCommPacket::~CServerSendCommPacket() {
    if (m_TextIDs != nullptr) ::operator delete(m_TextIDs);
    // Retail clears the pointer whether or not it was deleted (RC 06b4cd89, RS 06be7989).
    m_TextIDs = nullptr;
}

// RC 06b63190 / RS 06bf9370 (they differ only in the constant addresses). Part ids 2 and 3
// are not sent. The accessory loop is bounded by the signed count alone, re-read each pass:
// counts above 8 read on past m_AccessoryIDs into the fields that follow and, from 15 on, past
// the packet (as retail does). The extra-array loop is bounded by the signed byte. The
// quantized byte is computed before its reservation.
unsigned int CServerSendCommPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_SenderID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ReceiverID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_VoiceID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ReceiverIsOwnShip, 1)) return PACKET_ENCODE_OVERFLOW;
    if (m_ReceiverIsOwnShip != 0) {
        if (!stream.Put(&m_Body.m_PartIDs[0], 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_Body.m_PartIDs[1], 4)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char countByte = (unsigned char)m_Body.m_AccessoryCount;
        if (!stream.Put(&countByte, 1)) return PACKET_ENCODE_OVERFLOW;
        const unsigned int* ids = &m_Body.m_AccessoryIDs[0];
        for (int index = 0; index < (int)m_Body.m_AccessoryCount; ++index) {
            if (!stream.Put(&ids[index], 4)) return PACKET_ENCODE_OVERFLOW;
        }
    }
    if (!stream.Put(&m_CaptionIDs, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TextCount, 1)) return PACKET_ENCODE_OVERFLOW;
    for (int index = 0; index < (int)m_TextCount; ++index) {
        if (!stream.Put(&m_TextIDs[index], 4)) return PACKET_ENCODE_OVERFLOW;
    }
    const unsigned short lowWord = (unsigned short)m_PermutationIDs;
    if (!stream.Put(&lowWord, 2)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char quantized = RPCServerSendCommQuantize(&m_Duration);
    if (!stream.Put(&quantized, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b634b0 / RS 06bf9690. With the costume byte set: part ids 2 and 3 zeroed, and the
// accessory loop bounded by AccessoryCount re-read each pass -- counts 9..255 wrote on past
// m_AccessoryIDs in retail (the ninth id lands on AccessoryCount and becomes the new bound); the
// port fails them. A held extra array is replaced by new((signed) count * 4): RC checks that
// size without committing (0x17) and returns 5 when new fails; RS does neither in retail; the
// port checks in both. The last byte is expanded through x87 into +0x70.
unsigned int CServerSendCommPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_SenderID, 4)) return m_MarshalError;
    if (!stream.Get(&m_ReceiverID, 4)) return m_MarshalError;
    if (!stream.Get(&m_VoiceID, 4)) return m_MarshalError;
    if (!stream.Get(&m_ReceiverIsOwnShip, 1)) return m_MarshalError;
    if (m_ReceiverIsOwnShip != 0) {
        if (!stream.Get(&m_Body.m_PartIDs[0], 4)) return m_MarshalError;
        if (!stream.Get(&m_Body.m_PartIDs[1], 4)) return m_MarshalError;
        m_Body.m_PartIDs[2] = 0;
        m_Body.m_PartIDs[3] = 0;
        unsigned char countByte = 0;
        if (!stream.Get(&countByte, 1)) return m_MarshalError;
        // Retail stores the byte and reads that many ids into the eight m_AccessoryIDs, re-reading
        // the bound from the packet (RS 06bf9800, 06bf9839): the ninth id becomes the bound. The
        // port fails a count above the eight slots.
        if (countByte > RPC_COSTUME_ACCESSORY_SLOTS) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        m_Body.m_AccessoryCount = countByte;
        unsigned int* ids = &m_Body.m_AccessoryIDs[0];
        for (int index = 0; index < (int)m_Body.m_AccessoryCount; ++index) {
            if (!stream.Get(&ids[index], 4)) return m_MarshalError;
        }
    } else {
        m_Body.m_PartIDs[0] = 0;
        m_Body.m_PartIDs[1] = 0;
        m_Body.m_PartIDs[2] = 0;
        m_Body.m_PartIDs[3] = 0;
        m_Body.m_AccessoryCount = 0;
    }
    if (!stream.Get(&m_CaptionIDs, 4)) return m_MarshalError;
    if (!stream.Get(&m_TextCount, 1)) return m_MarshalError;
    // The game copies the ids into a record of sixteen (freelancer.exe 0053c044) with no bound.
    // The port fails a count above sixteen; a negative count fails the room test below.
    if (m_TextCount > RPC_COMM_TEXT_ID_SLOTS) {
        m_MarshalError = PACKET_DECODE_OVERRUN;
        return m_MarshalError;
    }
    const unsigned int extraBytes = (unsigned int)(int)m_TextCount * 4;
    // RC checks the size without committing (0x17) and returns 5 on a failed allocation; RS
    // allocates without a check and without a null test in retail. The port follows RC.
    if (!RPCWireFits(*this, extraBytes)) m_MarshalError = PACKET_DECODE_OVERRUN;
    if (m_MarshalError != 0) return m_MarshalError;
    if (m_TextIDs != nullptr) ::operator delete(m_TextIDs);
    m_TextIDs = static_cast<unsigned int*>(::operator new(extraBytes, std::nothrow));
    if (m_TextIDs == nullptr) return PACKET_NO_MEMORY;
    for (int index = 0; index < (int)m_TextCount; ++index) {
        if (!stream.Get(&m_TextIDs[index], 4)) return m_MarshalError;
    }
    unsigned short lowWord = 0;
    if (!stream.Get(&lowWord, 2)) return m_MarshalError;
    m_PermutationIDs = lowWord;
    unsigned char quantized = 0;
    if (!stream.Get(&quantized, 1)) return m_MarshalError;
    RPCServerSendCommExpand(quantized, &m_Duration);
    return stream.Finish(outLength, false);
}

// --- 0x54 MISCOBJUPDATE ---

// RC 06b4d0b0 / RS 06be7cd0.
CServerMiscObjUpdatePacket::CServerMiscObjUpdatePacket()
    : CDAPacket(FLPACKET_SERVER_MISCOBJUPDATE), m_Flags(0), m_PlayerID(0), m_ObjectID(0), m_Rank(0),
      m_SystemID(0), m_GroupID(0), m_MissionID(0), m_MissionSetBy(0), Field_0x50(0),
      m_Affiliation(NO_AFFILIATION), m_IDCount(0) {}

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
    m_IDCount = (unsigned char)m_IDs.size();
}

// RC 06b45aa0 / RS 06bfa8e0 (identical). The text length is the low word of the string's
// length, and that many characters are copied (the reservation is made for 0 as well); the
// id loop walks the vector, not m_IDCount.
unsigned int CServerMiscObjUpdatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_Flags, 2)) return PACKET_ENCODE_OVERFLOW;
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_OBJECT_ID) != 0) {
        if (!stream.Put(&m_ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0) {
        if (!stream.Put(&m_PlayerID, 4)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0) {
        if (!stream.Put(&m_GroupID, 4)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0) {
        if (!stream.Put(&m_MissionID, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_MissionSetBy, 4)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0) {
        const unsigned short length = (unsigned short)m_Text.size();
        if (!stream.Put(&length, 2)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(m_Text.c_str(), (unsigned int)length * 2)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0) {
        if (!stream.Put(&m_Affiliation, 4)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0) {
        if (!stream.Put(&m_Rank, 2)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0) {
        if (!stream.Put(&m_SystemID, 4)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0) {
        if (!stream.Put(&m_IDCount, 1)) return PACKET_ENCODE_OVERFLOW;
        for (std::vector<unsigned int>::const_iterator it = m_IDs.begin(); it != m_IDs.end(); ++it) {
            if (!stream.Put(&*it, 4)) return PACKET_ENCODE_OVERFLOW;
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
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_Flags, 2)) return m_MarshalError;
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_OBJECT_ID) != 0) {
        if (!stream.Get(&m_ObjectID, 4)) return m_MarshalError;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0) {
        if (!stream.Get(&m_PlayerID, 4)) return m_MarshalError;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0) {
        if (!stream.Get(&m_GroupID, 4)) return m_MarshalError;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0) {
        if (!stream.Get(&m_MissionID, 4)) return m_MarshalError;
        if (!stream.Get(&m_MissionSetBy, 4)) return m_MarshalError;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0) {
        unsigned short length = 0;
        if (!stream.Get(&length, 2)) return m_MarshalError;
        // RC counts the characters as bytes in this test (retail RC 06b45e40); the port keeps
        // that count and tests it in both builds (the 2 * length read below fails on its own).
        if (!RPCWireFits(*this, length)) m_MarshalError = PACKET_DECODE_OVERRUN;
        if (m_MarshalError != 0) return m_MarshalError;
        // The RS copy has no null test.
        wchar_t* chars = static_cast<wchar_t*>(std::malloc((unsigned int)length * 2 + 2u));
        if (chars == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(chars, (unsigned int)length * 2)) {
            std::free(chars);
            return m_MarshalError;
        }
        chars[length] = 0;
        m_Text.assign(chars, std::wcslen(chars));
        std::free(chars);
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0) {
        if (!stream.Get(&m_Affiliation, 4)) return m_MarshalError;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0) {
        if (!stream.Get(&m_Rank, 2)) return m_MarshalError;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0) {
        if (!stream.Get(&m_SystemID, 4)) return m_MarshalError;
    }
    if ((m_Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0) {
        if (!stream.Get(&m_IDCount, 1)) return m_MarshalError;
        for (unsigned int index = 0; index < (unsigned int)m_IDCount; ++index) {
            unsigned int id = 0;
            if (!stream.Get(&id, 4)) return m_MarshalError;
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
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    EncodeCreateObject(stream, m_Object);
    if (!stream.Put(&m_Destructible, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_MarkedBy, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!SinglePlayer()) {
        if (!stream.Put(&m_Affiliation, 4)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char quantized = RPCServerQuantize127(&m_Attitude);
        if (!stream.Put(&quantized, 1)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_NameASize, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(m_NameA, m_NameASize)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&m_NameBSize, 4)) return PACKET_ENCODE_OVERFLOW;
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
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    DecodeCreateObject(stream, m_Object);
    if (!stream.Get(&m_Destructible, 1)) return m_MarshalError;
    if (!stream.Get(&m_MarkedBy, 1)) return m_MarshalError;
    if (!SinglePlayer()) {
        if (!stream.Get(&m_Affiliation, 4)) return m_MarshalError;
        unsigned char quantized = 0;
        if (!stream.Get(&quantized, 1)) return m_MarshalError;
        RPCServerExpand127(quantized, &m_Attitude);
        unsigned int result = RPCWireDecodeOwnedBlock(*this, stream, m_NameASize, m_NameA);
        if (result != 0) return result;
        result = RPCWireDecodeOwnedBlock(*this, stream, m_NameBSize, m_NameB);
        if (result != 0) return result;
    }
    return stream.Finish(outLength, false);
}

// ===== end SERVER 0x40..0x5b =====
