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
    : CDAPacket(FLPACKET_SERVER_BURNFUSE), SourceID(0), ObjectID(0), FuseID(0), SubObjID(SUBOBJ_ID_NONE),
      AtT(0.0f), Lifetime(-1.0f), Lit(0) {}

// RC 06b62240 / RS 06bf8420. Both floats go through x87.
unsigned int CServerBurnFusePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&SourceID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&FuseID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&SubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(AtT)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(Lifetime)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Lit, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b62440 / RS 06bf8620: the floats are integer moves here.
unsigned int CServerBurnFusePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&SourceID, 4)) return MarshalError;
    if (!stream.Get(&ObjectID, 4)) return MarshalError;
    if (!stream.Get(&FuseID, 4)) return MarshalError;
    if (!stream.Get(&SubObjID, 2)) return MarshalError;
    if (!stream.Get(&AtT, 4)) return MarshalError;
    if (!stream.Get(&Lifetime, 4)) return MarshalError;
    if (!stream.Get(&Lit, 1)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x44 REQUEST_RETURNED ---
// RC 06b5a540 / RS 06bf2a20: 7 body bytes, no padding byte.
unsigned int CServerRequestReturnedPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&RequestType, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Response, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&DockPort, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5a6b0 / RS 06bf2b90.
unsigned int CServerRequestReturnedPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, 4)) return MarshalError;
    if (!stream.Get(&RequestType, 1)) return MarshalError;
    if (!stream.Get(&Response, 1)) return MarshalError;
    if (!stream.Get(&DockPort, 1)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x45 SET_MISSION_MESSAGE ---
// RC 06b4b860 / RS 06be6380 (scalar deleting dtors 06b4b840 / 06be6360).
CServerSetMissionMessagePacket::~CServerSetMissionMessagePacket() {
    if (TextData != nullptr) ::operator delete(TextData);
}

// RC 06b5fc90 / RS 06bf44e0: the block goes out even when textSize is 0.
unsigned int CServerSetMissionMessagePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Type, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TextSize, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(TextData, TextSize)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5fde0 / RS 06bf4630.
unsigned int CServerSetMissionMessagePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Type, 4)) return MarshalError;
    // RS 06bf46a2 / 06bf46ac: the block helper's status is discarded and 0 is stored over
    // marshalError, so an overrunning block decodes as success. The port returns the helper's
    // failure.
    const unsigned int result = RPCWireDecodeOwnedBlock(*this, stream, TextSize, TextData);
    if (result != 0) return result;
    return stream.Finish(outLength, false);
}

// --- 0x46 MARKOBJ ---
// RC 06b5ee40 / RS 06bf3690.
unsigned int CServerMarkObjPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&MarkType, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5ef60 / RS 06bf37b0.
unsigned int CServerMarkObjPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, 4)) return MarshalError;
    if (!stream.Get(&MarkType, 1)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x47 CFGINTERFACENOTIFICATION ---
// RC 06b5f070 / RS 06bf38c0: the byte travels between the two dwords.
unsigned int CServerCfgInterfaceNotificationPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&NotifType, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Enable, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Param, 4)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5f1c0 / RS 06bf3a10.
unsigned int CServerCfgInterfaceNotificationPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&NotifType, 4)) return MarshalError;
    if (!stream.Get(&Enable, 1)) return MarshalError;
    if (!stream.Get(&Param, 4)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x4a SETGUIDEDTARGET ---
// RC 06b62ee0 / RS 06bf90c0.
unsigned int CServerSetGuidedTargetPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&GuidedID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TargetID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TargetSubObjID, 2)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b63030 / RS 06bf9210.
unsigned int CServerSetGuidedTargetPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&GuidedID, 4)) return MarshalError;
    if (!stream.Get(&TargetID, 4)) return MarshalError;
    if (!stream.Get(&TargetSubObjID, 2)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x4b SET_CAMERA ---
// RC ctor 06b4b6c0 / RS 06be61e0: +0x20..+0x28 = 0, +0x2c = 1.0f, +0x30..+0x38 = 0.
CServerSetCameraPacket::CServerSetCameraPacket() : CDAPacket(FLPACKET_SERVER_SET_CAMERA) {
    Position = {0.0f, 0.0f, 0.0f};
    Orientation.w = 1.0f;
    Orientation.x = 0.0f;
    Orientation.y = 0.0f;
    Orientation.z = 0.0f;
}

// RC 06b5f7b0 / RS 06bf4000: m_Position and m_Orientation through the integer copiers 06b3a160 /
// 06b39ec0, the two floats through x87.
unsigned int CServerSetCameraPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Position, 12)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Orientation, 16)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(Fov)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(Aspect)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b5f990 / RS 06bf41e0: all integer copies.
unsigned int CServerSetCameraPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Position, 12)) return MarshalError;
    if (!stream.Get(&Orientation, 16)) return MarshalError;
    if (!stream.Get(&Fov, 4)) return MarshalError;
    if (!stream.Get(&Aspect, 4)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x51 USE_ITEM ---
// RC 06b63850 / RS 06bf9a00.
unsigned int CServerUseItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&EquipID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Count, 2)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b639a0 / RS 06bf9b50.
unsigned int CServerUseItemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, 4)) return MarshalError;
    if (!stream.Get(&EquipID, 2)) return MarshalError;
    if (!stream.Get(&Count, 2)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x53 FORMATION_UPDATE ---
// RC ctor 06b4d010 / RS 06be7c30: all four dwords zero.
CServerFormationUpdatePacket::CServerFormationUpdatePacket()
    : CDAPacket(FLPACKET_SERVER_FORMATION_UPDATE), LeaderID(0) {
    Offset = {0.0f, 0.0f, 0.0f};
}

// RC 06b63d60 / RS 06bfa330: m_Offset through the integer copier 06b3a160.
unsigned int CServerFormationUpdatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&LeaderID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Offset, 12)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b63eb0 / RS 06bfa480.
unsigned int CServerFormationUpdatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&LeaderID, 4)) return MarshalError;
    if (!stream.Get(&Offset, 12)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x55 OBJECTCARGOUPDATE ---
// RC ctor 06b4d160 / RS 06be7da0.
CServerObjectCargoUpdatePacket::CServerObjectCargoUpdatePacket()
    : CDAPacket(FLPACKET_SERVER_OBJECTCARGOUPDATE), ObjectID(0), ArchID(0), EquipID(0), Count(1), Status(1.0f),
      Mission(0) {}

// RC 06b64040 / RS 06bfb4c0. m_Status goes through x87.
unsigned int CServerObjectCargoUpdatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ArchID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&EquipID, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Count, 2)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(Status)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Mission, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b64210 / RS 06bfb690.
unsigned int CServerObjectCargoUpdatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, 4)) return MarshalError;
    if (!stream.Get(&ArchID, 4)) return MarshalError;
    if (!stream.Get(&EquipID, 2)) return MarshalError;
    if (!stream.Get(&Count, 2)) return MarshalError;
    if (!stream.Get(&Status, 4)) return MarshalError;
    if (!stream.Get(&Mission, 1)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x57 SET_MUSIC ---
// RC 06b645b0 / RS 06bfba30. The float goes through x87.
unsigned int CServerSetMusicPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&SpaceMusic, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&DangerMusic, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&BattleMusic, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&OverrideMusic, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&NoLoop, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(Fade)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b64780 / RS 06bfbc00.
unsigned int CServerSetMusicPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&SpaceMusic, 4)) return MarshalError;
    if (!stream.Get(&DangerMusic, 4)) return MarshalError;
    if (!stream.Get(&BattleMusic, 4)) return MarshalError;
    if (!stream.Get(&OverrideMusic, 4)) return MarshalError;
    if (!stream.Get(&NoLoop, 1)) return MarshalError;
    if (!stream.Get(&Fade, 4)) return MarshalError;
    return stream.Finish(outLength, false);
}

// --- 0x4d LOADHINT ---
// RC 06b42f00 / RS 06bdbc10.
CServerLoadHintPacket::~CServerLoadHintPacket() {
    if (Data != nullptr) {
        ::operator delete(Data);
        Data = nullptr;
    }
}

// RC 06b42f40 (SendServerLoadHint's setter): no null test; a block already held is not released.
void CServerLoadHintPacket::SetData(const unsigned char* inData, unsigned int inSize) {
    Data = static_cast<unsigned char*>(::operator new(inSize, std::nothrow));
    std::memcpy(Data, inData, inSize);
    Size = inSize;
}

// RC 06b42f90 / RS 06bdbca0.
unsigned int CServerLoadHintPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Size, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Kind, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(Data, Size)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b430e0: the body is checked without committing (0x17); a failed allocation returns 5.
// RS 06bdbdf0: no prior check in retail and no null test. A block already held is overwritten.
unsigned int CServerLoadHintPacket::Decode(const unsigned char* buffer,
    unsigned int inSize, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), inSize);
    if (!stream.Get(&Size, 4)) return MarshalError;
    if (!stream.Get(&Kind, 4)) return MarshalError;
    if (!RPCWireFits(*this, Size)) MarshalError = PACKET_DECODE_OVERRUN;
    if (MarshalError != 0) return MarshalError;
    Data = static_cast<unsigned char*>(::operator new(Size, std::nothrow));
    if (Data == nullptr) return PACKET_NO_MEMORY;
    if (!stream.Get(Data, Size)) return MarshalError;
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
    Directive.Field_0x04 = 0;
    Directive.DockApproachCleared = 0;
    Directive.DelaySeconds = 0.0f;
    Directive.DockObjectID = 0;
    Directive.DockSecondaryObjectID = 0;
    Directive.DockPortIndex = -1;
    Directive.ProxTargetID = 0;
    Directive.ProxNearDist = 0.0f;
    Directive.ProxFarDist = 0.0f;
    Directive.FollowTargetID = 0;
    Directive.FollowDistance = 0.0f;
    Directive.FollowOffset = {0.0f, 0.0f, 0.0f};
    Directive.FollowEngageRange = 0.0f;
    Directive.GotoMode = GOTO_KIND_NONE;
    Directive.GotoDestination = {0.0f, 0.0f, 0.0f};
    Directive.GotoTargetID = 0;
    Directive.SplineP1 = RPCDirectiveBlock{0u, 0u, 0u};
    Directive.SplineP2 = RPCDirectiveBlock{0u, 0u, 0u};
    Directive.SplineP0 = RPCDirectiveBlock{0u, 0u, 0u};
    Directive.SplineP3 = RPCDirectiveBlock{0u, 0u, 0u};
    Directive.GotoRange = 0.0f;
    Directive.GotoSpeed = 0.0f;
    Directive.GotoFlyThrough = 0;
    Directive.Field_0x8d = 0;
    Directive.GotoCruise = 0;
    Directive.GotoNoCruise = 0;
    Directive.GotoDisableAvoidance = 0;
}

// The copy inlined in the sender RC 06b35f40 (source -> packet +0x20).
void CServerSetDirectivePacket::SetDirective(const PayloadServerSetDirective& source) {
    RPCServerCopyDirectiveFields(&Directive, &source);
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
    RPCServerCopyDirectiveFields(cached, &Directive);
    SetMarshalBuffer(cached + 0x94);
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b434d0 / RS 06bdc1c0 (identical): one 0x94-byte reservation and the field copy.
unsigned int CServerSetDirectivePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Reserve(0x94, PACKET_DECODE_OVERRUN)) return MarshalError;
    RPCServerCopyDirectiveFields(&Directive, MarshalBuffer());
    stream.CommitReadPointer(0x94);
    return stream.Finish(outLength, false);
}

// --- 0x52 PLAYERLIST ---

// RC 06b466a0 / RS 06bf9f40. Retail clears m_PlayerID, then frees m_Name when set and clears
// the pointer.
CServerPlayerListPacket::~CServerPlayerListPacket() {
    PlayerID = 0;
    if (Name != nullptr) {
        std::free(Name);
        Name = nullptr;
    }
}

// RC 06b466f0 (the setter all three senders call); the _wcsdup result is not null-tested.
void CServerPlayerListPacket::SetEntry(const wchar_t* inName, unsigned int inPlayerID) {
    PlayerID = inPlayerID;
    if (Name != nullptr) {
        std::free(Name);
        Name = nullptr;
    }
    if (inName != nullptr) {
        Name = _wcsdup(inName);
    }
}

// RC 06b46730 / RS 06bf9fb0 (identical): m_Kind, m_PlayerID, the byte +0x2c, then the
// character count as one byte -- the low byte of wcslen + 1 (it wraps for 255+ characters),
// 0 for a null m_Name -- and, when it is not 0, count * 2 bytes from m_Name.
unsigned int CServerPlayerListPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Kind, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&PlayerID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&AlreadyPresent, 1)) return PACKET_ENCODE_OVERFLOW;
    unsigned char count = 0;
    if (Name != nullptr) {
        count = (unsigned char)(std::wcslen(Name) + 1);
    }
    if (!stream.Put(&count, 1)) return PACKET_ENCODE_OVERFLOW;
    if (count != 0) {
        if (!stream.PutBlock(Name, (unsigned int)count * 2)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b46900 / RS 06bfa180. A zero count leaves m_Name as it was. RC checks the body without
// committing (0x17) before malloc; RS has no prior check in retail. No null test of malloc's
// result, and a m_Name already held is overwritten, not freed.
unsigned int CServerPlayerListPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Kind, 4)) return MarshalError;
    if (!stream.Get(&PlayerID, 4)) return MarshalError;
    if (!stream.Get(&AlreadyPresent, 1)) return MarshalError;
    unsigned char count = 0;
    if (!stream.Get(&count, 1)) return MarshalError;
    if (count != 0) {
        const unsigned int bytes = (unsigned int)count * 2;
        // RC checks the body without committing (0x17) before malloc; RS has no prior check in
        // retail. The port tests the room before allocating in both builds.
        if (!RPCWireFits(*this, bytes)) MarshalError = PACKET_DECODE_OVERRUN;
        if (MarshalError != 0) return MarshalError;
        Name = static_cast<wchar_t*>(std::malloc(bytes));
        if (!stream.Get(Name, bytes)) return MarshalError;
        // SendServerPlayerListAdd (freelancer.exe 005a63b6) runs wcslen on the name; retail does
        // not terminate it. The port fails a name whose last character is not 0.
        if (Name[count - 1] != L'\0') {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
    }
    return stream.Finish(outLength, false);
}

// --- 0x48 SETCOLLISIONGROUPS ---

// RC 06b3a360 (SendServerSetCollisionGroups's setter): the list's operator=.
void CServerSetCollisionGroupsPacket::SetGroups(const std::list<CollisionGroupDesc>& source) {
    Groups = source;
}

// RC 06b62b20 / RS 06bf8d00; payload helper RC 06b3a180 / RS 06bda4e0, whose nonzero return is
// returned as is.
unsigned int CServerSetCollisionGroupsPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned int result = RPCWireEncodeCollisionGroups(stream, Groups);
    if (result != 0) return result;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b62bf0 / RS 06bf8dd0; payload helper RC 06b3a230 / RS 06bda590, whose nonzero return is
// returned as is.
unsigned int CServerSetCollisionGroupsPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    const unsigned int result = RPCWireDecodeCollisionGroups(*this, stream, Groups);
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
    : CDAPacket(FLPACKET_SERVER_SENDCOMM), TextIDs(nullptr), ReceiverIsOwnShip(1) {
    Body.PartIDs[0] = 0;
    Body.PartIDs[1] = 0;
    Body.PartIDs[2] = 0;
    Body.PartIDs[3] = 0;
    Body.AccessoryCount = 0;
}

// RC 06b4cd70 / RS 06be7970.
CServerSendCommPacket::~CServerSendCommPacket() {
    if (TextIDs != nullptr) ::operator delete(TextIDs);
    // Retail clears the pointer whether or not it was deleted (RC 06b4cd89, RS 06be7989).
    TextIDs = nullptr;
}

// RC 06b63190 / RS 06bf9370 (they differ only in the constant addresses). Part ids 2 and 3
// are not sent. The accessory loop is bounded by the signed count alone, re-read each pass:
// counts above 8 read on past accessoryIDs into the fields that follow and, from 15 on, past
// the packet (as retail does). The extra-array loop is bounded by the signed byte. The
// quantized byte is computed before its reservation.
unsigned int CServerSendCommPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&SenderID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ReceiverID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&VoiceID, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ReceiverIsOwnShip, 1)) return PACKET_ENCODE_OVERFLOW;
    if (ReceiverIsOwnShip != 0) {
        if (!stream.Put(&Body.PartIDs[0], 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&Body.PartIDs[1], 4)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char countByte = (unsigned char)Body.AccessoryCount;
        if (!stream.Put(&countByte, 1)) return PACKET_ENCODE_OVERFLOW;
        const unsigned int* ids = &Body.AccessoryIDs[0];
        for (int index = 0; index < (int)Body.AccessoryCount; ++index) {
            if (!stream.Put(&ids[index], 4)) return PACKET_ENCODE_OVERFLOW;
        }
    }
    if (!stream.Put(&CaptionIDs, 4)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TextCount, 1)) return PACKET_ENCODE_OVERFLOW;
    for (int index = 0; index < (int)TextCount; ++index) {
        if (!stream.Put(&TextIDs[index], 4)) return PACKET_ENCODE_OVERFLOW;
    }
    const unsigned short lowWord = (unsigned short)PermutationIDs;
    if (!stream.Put(&lowWord, 2)) return PACKET_ENCODE_OVERFLOW;
    const unsigned char quantized = RPCServerSendCommQuantize(&Duration);
    if (!stream.Put(&quantized, 1)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b634b0 / RS 06bf9690. With the costume byte set: part ids 2 and 3 zeroed, and the
// accessory loop bounded by AccessoryCount re-read each pass -- counts 9..255 wrote on past
// accessoryIDs in retail (the ninth id lands on AccessoryCount and becomes the new bound); the
// port fails them. A held extra array is replaced by new((signed) count * 4): RC checks that
// size without committing (0x17) and returns 5 when new fails; RS does neither in retail; the
// port checks in both. The last byte is expanded through x87 into +0x70.
unsigned int CServerSendCommPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&SenderID, 4)) return MarshalError;
    if (!stream.Get(&ReceiverID, 4)) return MarshalError;
    if (!stream.Get(&VoiceID, 4)) return MarshalError;
    if (!stream.Get(&ReceiverIsOwnShip, 1)) return MarshalError;
    if (ReceiverIsOwnShip != 0) {
        if (!stream.Get(&Body.PartIDs[0], 4)) return MarshalError;
        if (!stream.Get(&Body.PartIDs[1], 4)) return MarshalError;
        Body.PartIDs[2] = 0;
        Body.PartIDs[3] = 0;
        unsigned char countByte = 0;
        if (!stream.Get(&countByte, 1)) return MarshalError;
        // Retail stores the byte and reads that many ids into the eight accessoryIDs, re-reading
        // the bound from the packet (RS 06bf9800, 06bf9839): the ninth id becomes the bound. The
        // port fails a count above the eight slots.
        if (countByte > RPC_COSTUME_ACCESSORY_SLOTS) {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        Body.AccessoryCount = countByte;
        unsigned int* ids = &Body.AccessoryIDs[0];
        for (int index = 0; index < (int)Body.AccessoryCount; ++index) {
            if (!stream.Get(&ids[index], 4)) return MarshalError;
        }
    } else {
        Body.PartIDs[0] = 0;
        Body.PartIDs[1] = 0;
        Body.PartIDs[2] = 0;
        Body.PartIDs[3] = 0;
        Body.AccessoryCount = 0;
    }
    if (!stream.Get(&CaptionIDs, 4)) return MarshalError;
    if (!stream.Get(&TextCount, 1)) return MarshalError;
    // The game copies the ids into a record of sixteen (freelancer.exe 0053c044) with no bound.
    // The port fails a count above sixteen; a negative count fails the room test below.
    if (TextCount > RPC_COMM_TEXT_ID_SLOTS) {
        MarshalError = PACKET_DECODE_OVERRUN;
        return MarshalError;
    }
    const unsigned int extraBytes = (unsigned int)(int)TextCount * 4;
    // RC checks the size without committing (0x17) and returns 5 on a failed allocation; RS
    // allocates without a check and without a null test in retail. The port follows RC.
    if (!RPCWireFits(*this, extraBytes)) MarshalError = PACKET_DECODE_OVERRUN;
    if (MarshalError != 0) return MarshalError;
    if (TextIDs != nullptr) ::operator delete(TextIDs);
    TextIDs = static_cast<unsigned int*>(::operator new(extraBytes, std::nothrow));
    if (TextIDs == nullptr) return PACKET_NO_MEMORY;
    for (int index = 0; index < (int)TextCount; ++index) {
        if (!stream.Get(&TextIDs[index], 4)) return MarshalError;
    }
    unsigned short lowWord = 0;
    if (!stream.Get(&lowWord, 2)) return MarshalError;
    PermutationIDs = lowWord;
    unsigned char quantized = 0;
    if (!stream.Get(&quantized, 1)) return MarshalError;
    RPCServerSendCommExpand(quantized, &Duration);
    return stream.Finish(outLength, false);
}

// --- 0x54 MISCOBJUPDATE ---

// RC 06b4d0b0 / RS 06be7cd0.
CServerMiscObjUpdatePacket::CServerMiscObjUpdatePacket()
    : CDAPacket(FLPACKET_SERVER_MISCOBJUPDATE), Flags(0), PlayerID(0), ObjectID(0), Rank(0),
      SystemID(0), GroupID(0), MissionID(0), MissionSetBy(0), Field_0x50(0),
      Affiliation(NO_AFFILIATION), IDCount(0) {}

// RC 06b45830.
void CServerMiscObjUpdatePacket::SetObjectID(unsigned int value) {
    Flags |= MISC_OBJ_UPDATE_FLAG_OBJECT_ID;
    ObjectID = value;
}

// RC 06b45840.
void CServerMiscObjUpdatePacket::SetPlayerID(unsigned int value) {
    Flags |= MISC_OBJ_UPDATE_FLAG_PLAYER_ID;
    PlayerID = value;
}

// RC 06b45850.
void CServerMiscObjUpdatePacket::SetAffiliation(unsigned int value) {
    Flags |= MISC_OBJ_UPDATE_FLAG_AFFILIATION;
    Affiliation = value;
}

// RC 06b45860.
void CServerMiscObjUpdatePacket::SetGroupID(unsigned int value) {
    Flags |= MISC_OBJ_UPDATE_FLAG_GROUP_ID;
    GroupID = value;
}

// RC 06b45870.
void CServerMiscObjUpdatePacket::SetMission(unsigned int inMissionID, unsigned int inMissionSetBy) {
    Flags |= MISC_OBJ_UPDATE_FLAG_MISSION;
    MissionID = inMissionID;
    MissionSetBy = inMissionSetBy;
}

// RC 06b45890 (VC6 basic_string<unsigned short>::assign).
void CServerMiscObjUpdatePacket::SetText(const std::wstring& source) {
    Flags |= MISC_OBJ_UPDATE_FLAG_TEXT;
    Text.assign(source);
}

// RC 06b45a40.
void CServerMiscObjUpdatePacket::SetSystemID(unsigned int value) {
    Flags |= MISC_OBJ_UPDATE_FLAG_SYSTEM_ID;
    SystemID = value;
}

// RC 06b45a50.
void CServerMiscObjUpdatePacket::SetRank(unsigned short value) {
    Flags |= MISC_OBJ_UPDATE_FLAG_RANK;
    Rank = value;
}

// RC 06b45a60: idCount keeps the low byte of the size.
void CServerMiscObjUpdatePacket::AddID(unsigned int id) {
    Flags |= MISC_OBJ_UPDATE_FLAG_IDS;
    IDs.push_back(id);
    IDCount = (unsigned char)IDs.size();
}

// RC 06b45aa0 / RS 06bfa8e0 (identical). The text length is the low word of the string's
// length, and that many characters are copied (the reservation is made for 0 as well); the
// id loop walks the vector, not idCount.
unsigned int CServerMiscObjUpdatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Flags, 2)) return PACKET_ENCODE_OVERFLOW;
    if ((Flags & MISC_OBJ_UPDATE_FLAG_OBJECT_ID) != 0) {
        if (!stream.Put(&ObjectID, 4)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0) {
        if (!stream.Put(&PlayerID, 4)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0) {
        if (!stream.Put(&GroupID, 4)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0) {
        if (!stream.Put(&MissionID, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&MissionSetBy, 4)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0) {
        const unsigned short length = (unsigned short)Text.size();
        if (!stream.Put(&length, 2)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(Text.c_str(), (unsigned int)length * 2)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0) {
        if (!stream.Put(&Affiliation, 4)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0) {
        if (!stream.Put(&Rank, 2)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0) {
        if (!stream.Put(&SystemID, 4)) return PACKET_ENCODE_OVERFLOW;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0) {
        if (!stream.Put(&IDCount, 1)) return PACKET_ENCODE_OVERFLOW;
        for (std::vector<unsigned int>::const_iterator it = IDs.begin(); it != IDs.end(); ++it) {
            if (!stream.Put(&*it, 4)) return PACKET_ENCODE_OVERFLOW;
        }
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b45e40 / RS 06bfac80, the same order as Encode. The text goes through a malloc'd buffer
// of length + 1 characters and is assigned up to the first null. RC checks the length
// (characters counted as bytes, not * 2) without committing (0x17) and returns 5 when malloc
// fails; RS does neither in retail. Retail leaks the buffer when the characters overrun the
// block; the port frees it. The ids are appended (the vector is not cleared first); idCount,
// re-read each pass, bounds the loop.
unsigned int CServerMiscObjUpdatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Flags, 2)) return MarshalError;
    if ((Flags & MISC_OBJ_UPDATE_FLAG_OBJECT_ID) != 0) {
        if (!stream.Get(&ObjectID, 4)) return MarshalError;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0) {
        if (!stream.Get(&PlayerID, 4)) return MarshalError;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0) {
        if (!stream.Get(&GroupID, 4)) return MarshalError;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0) {
        if (!stream.Get(&MissionID, 4)) return MarshalError;
        if (!stream.Get(&MissionSetBy, 4)) return MarshalError;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0) {
        unsigned short length = 0;
        if (!stream.Get(&length, 2)) return MarshalError;
        // RC counts the characters as bytes in this test (retail RC 06b45e40); the port keeps
        // that count and tests it in both builds (the 2 * length read below fails on its own).
        if (!RPCWireFits(*this, length)) MarshalError = PACKET_DECODE_OVERRUN;
        if (MarshalError != 0) return MarshalError;
        // The RS copy has no null test.
        wchar_t* chars = static_cast<wchar_t*>(std::malloc((unsigned int)length * 2 + 2u));
        if (chars == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(chars, (unsigned int)length * 2)) {
            std::free(chars);
            return MarshalError;
        }
        chars[length] = 0;
        Text.assign(chars, std::wcslen(chars));
        std::free(chars);
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0) {
        if (!stream.Get(&Affiliation, 4)) return MarshalError;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0) {
        if (!stream.Get(&Rank, 2)) return MarshalError;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0) {
        if (!stream.Get(&SystemID, 4)) return MarshalError;
    }
    if ((Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0) {
        if (!stream.Get(&IDCount, 1)) return MarshalError;
        for (unsigned int index = 0; index < (unsigned int)IDCount; ++index) {
            unsigned int id = 0;
            if (!stream.Get(&id, 4)) return MarshalError;
            IDs.push_back(id);
        }
    }
    return stream.Finish(outLength, false);
}

// --- 0x42 CREATESOLAR ---

// RC 06b4c810 / RS 06be7410: the block occupies +0x20..+0x9b; +0xb0 and +0xb4 are left
// uninitialized.
CServerCreateSolarPacket::CServerCreateSolarPacket()
    : CDAPacket(FLPACKET_SERVER_CREATESOLAR), Destructible(0), MarkedBy(0), NameASize(0), NameA(nullptr),
      NameBSize(0), NameB(nullptr) {}

// RC 06b4c920 / RS 06be7520: nameB (+0xac) then nameA (+0xa4), neither cleared.
CServerCreateSolarPacket::~CServerCreateSolarPacket() {
    if (NameB != nullptr) ::operator delete(NameB);
    if (NameA != nullptr) ::operator delete(NameA);
}

// RC 06b62640 / RS 06bf8820. The block helper's return is discarded; its sticky error stops
// the first byte. The attitude byte is quantized after affiliation is written and before its
// own reservation.
unsigned int CServerCreateSolarPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    EncodeCreateObject(stream, Object);
    if (!stream.Put(&Destructible, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&MarkedBy, 1)) return PACKET_ENCODE_OVERFLOW;
    if (!SinglePlayer()) {
        if (!stream.Put(&Affiliation, 4)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char quantized = RPCServerQuantize127(&Attitude);
        if (!stream.Put(&quantized, 1)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&NameASize, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(NameA, NameASize)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&NameBSize, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(NameB, NameBSize)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b62900 / RS 06bf8ae0. The block helper's return is discarded. Outside single player the
// two name blocks (RC 06b4eb30 / RS 06bec240) have their status discarded and 0 is stored over
// marshalError (RS 06bf8c2d), so an overrunning name block decodes as success in retail. The
// port returns the failure.
unsigned int CServerCreateSolarPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    DecodeCreateObject(stream, Object);
    if (!stream.Get(&Destructible, 1)) return MarshalError;
    if (!stream.Get(&MarkedBy, 1)) return MarshalError;
    if (!SinglePlayer()) {
        if (!stream.Get(&Affiliation, 4)) return MarshalError;
        unsigned char quantized = 0;
        if (!stream.Get(&quantized, 1)) return MarshalError;
        RPCServerExpand127(quantized, &Attitude);
        unsigned int result = RPCWireDecodeOwnedBlock(*this, stream, NameASize, NameA);
        if (result != 0) return result;
        result = RPCWireDecodeOwnedBlock(*this, stream, NameBSize, NameB);
        if (result != 0) return result;
    }
    return stream.Finish(outLength, false);
}

// ===== end SERVER 0x40..0x5b =====
