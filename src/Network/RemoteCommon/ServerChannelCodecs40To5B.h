// The server packet classes of ids 0x40..0x5b (defined in ServerChannelCodecs40To5B.cpp).
//
// Not standalone: included at the end of ServerChannelCodecs.h, whose includes and
// declarations it relies on.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#pragma once

#include "ServerChannelCodecs.h"

// ===== SERVER 0x40..0x5b =====
// Native SERVER classes of 0x40..0x5b shared by both remote DLLs. RC and RS build the
// same layouts, constructors and wire bodies for every ID here;
// a body whose RC and RS listings differ says so at its definition. Constructors write
// exactly what the native constructors write; the rest stays as retail leaves it.

// One-scalar and empty bodies. Encode: header, one reserved field, end, stats.
// 0x40 SETMISSIONFAILURES  RC 06b4c670/06b4c6b0, RS 06be7270/06be72b0; ctor leaves +0x20.
using CServerSetMissionFailuresPacket = CScalarPacket<FLPACKET_SERVER_SETMISSIONFAILURES, unsigned int, false>;
// 0x43 SET_STORY_CUE       RC 06b4b5e0/06b4b620, RS 06be6100/06be6140; ctor leaves +0x20.
using CServerSetStoryCuePacket = CScalarPacket<FLPACKET_SERVER_SET_STORY_CUE, unsigned int, false>;
// 0x56 SENDNNMESSAGE       RC 06b4d1c0/06b4d200, RS 06be7e00/06be7e40; ctor zeroes +0x20.
using CServerSendNNMessagePacket = CScalarPacket<FLPACKET_SERVER_SENDNNMESSAGE, unsigned int, true>;
// 0x59 PLAY_SOUND_EFFECT   RC 06b4d3a0/06b4d3e0, RS 06be7fe0/06be8020; ctor leaves +0x20.
using CServerPlaySoundEffectPacket = CScalarPacket<FLPACKET_SERVER_PLAY_SOUND_EFFECT, unsigned int, false>;
// 0x5a GFMISSIONVENDORWHYEMPTY  RC 06b4c3f0/06b4c430, RS 06be6ff0/06be7030; one byte, unset.
using CServerGFMissionVendorWhyEmptyPacket = CScalarPacket<FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY, unsigned char, false>;
// 0x5b MISSIONSAVEA        RC 06b4d440/06b4d480, RS 06be8080/06be80c0; ctor leaves +0x20.
using CServerMissionSaveAPacket = CScalarPacket<FLPACKET_SERVER_MISSIONSAVEA, unsigned int, false>;
// 0x49 SETHULLSTATUS       one float; ctor zeroes +0x20.
using CSetHullStatusPacket = CScalarPacket<FLPACKET_SERVER_SETHULLSTATUS, float>;
// 0x4c REVERT_CAMERA       RC 06b4b730/06b4b770, RS 06be6250/06be6290; header only.
using CServerRevertCameraPacket = CEmptyPacket<FLPACKET_SERVER_REVERT_CAMERA>;
// 0x58 CANCEL_MUSIC        RC 06b4d300/06b4d340, RS 06be7f40/06be7f80; header only.
using CServerCancelMusicPacket = CEmptyPacket<FLPACKET_SERVER_CANCEL_MUSIC>;

// 0x41 FLPACKET_SERVER_BURNFUSE. RC 06b4c710 / ctor 06b4c750, RS 06be7310 / 06be7350.
// The argument is ServerBurnFuseInfo (IClientArgs.h). Wire: three dwords, word,
// two floats (x87 on encode, raw on decode), byte.
class CServerBurnFusePacket : public CDAPacket {
public:
    CServerBurnFusePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerBurnFusePacket>(outPacket);
    }
    unsigned int m_SourceID;      // +0x20
    unsigned int m_ObjectID;      // +0x24
    unsigned int m_FuseID;        // +0x28
    unsigned short m_SubObjID;    // +0x2c  ctor: SUBOBJ_ID_NONE
    float m_AtT;                  // +0x30
    float m_Lifetime;             // +0x34  ctor: -1.0f
    unsigned char m_Lit;         // +0x38  raw byte
};

// 0x44 FLPACKET_SERVER_REQUEST_RETURNED. RC 06b4b0a0 / ctor 06b4b0e0, RS 06be5bc0 /
// 06be5c00; the ctor writes no payload field. Wire: dword and three bytes (7 bytes).
class CServerRequestReturnedPacket : public CDAPacket {
public:
    CServerRequestReturnedPacket() : CDAPacket(FLPACKET_SERVER_REQUEST_RETURNED) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerRequestReturnedPacket>(outPacket);
    }
    unsigned int m_ObjectID;        // +0x20  SendServerRequestReturned shipID (Server: the requesting object's id)
    unsigned char m_RequestType;    // +0x24  A2 low byte; the receiver zero-extends it
    unsigned char m_Response;       // +0x25  A3 low byte; the receiver sign-extends it
    unsigned char m_DockPort;     // +0x26  A4 low byte; sign-extended. TODO: meaning
};

// 0x45 FLPACKET_SERVER_SET_MISSION_MESSAGE. RC 06b4b7d0 / ctor 06b4b810 / dtor
// 06b4b860, RS 06be62f0 / 06be6330 / 06be6360. The ctor zeroes the block; the
// destructor releases it with operator delete. Wire: m_Type, then the flattened
// SetMissionMessageInfo::text as a length-prefixed block.
class CServerSetMissionMessagePacket : public CDAPacket {
public:
    CServerSetMissionMessagePacket() : CDAPacket(FLPACKET_SERVER_SET_MISSION_MESSAGE), m_TextSize(0), m_TextData(nullptr) {}
    ~CServerSetMissionMessagePacket() override;
    CServerSetMissionMessagePacket(const CServerSetMissionMessagePacket&) = delete;
    CServerSetMissionMessagePacket& operator=(const CServerSetMissionMessagePacket&) = delete;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerSetMissionMessagePacket>(outPacket);
    }
    unsigned int m_TextSize;        // +0x20
    unsigned char* m_TextData;      // +0x24  owned, operator new / operator delete
    unsigned int m_Type;            // +0x28  SetMissionMessageInfo::type; ctor leaves it
};

// 0x46 FLPACKET_SERVER_MARKOBJ. RC 06b4b3f0 / ctor 06b4b430, RS 06be5f10 / 06be5f50;
// the ctor writes no payload field. Wire: dword, byte.
class CServerMarkObjPacket : public CDAPacket {
public:
    CServerMarkObjPacket() : CDAPacket(FLPACKET_SERVER_MARKOBJ) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerMarkObjPacket>(outPacket);
    }
    unsigned int m_ObjectID;        // +0x20  pub::Player::MarkObj obj_id
    unsigned char m_MarkType;       // +0x24  low byte of mark_type
};

// 0x47 FLPACKET_SERVER_CFGINTERFACENOTIFICATION. RC 06b4b490 / ctor 06b4b4d0, RS
// 06be5fb0 / 06be5ff0; the ctor writes no payload field. Wire: +0x20, the byte +0x28,
// then +0x24. The sender copies the byte raw; only the receiver normalizes it.
class CServerCfgInterfaceNotificationPacket : public CDAPacket {
public:
    CServerCfgInterfaceNotificationPacket() : CDAPacket(FLPACKET_SERVER_CFGINTERFACENOTIFICATION) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerCfgInterfaceNotificationPacket>(outPacket);
    }
    unsigned int m_NotifType;       // +0x20
    unsigned int m_Param;           // +0x24
    unsigned char m_Enable;        // +0x28  raw byte
};

// 0x4a FLPACKET_SERVER_SETGUIDEDTARGET. RC 06b4cc30 / ctor 06b4cc70, RS 06be7830 /
// 06be7870; the ctor zeroes all three fields. Wire: dword, dword, word.
class CServerSetGuidedTargetPacket : public CDAPacket {
public:
    CServerSetGuidedTargetPacket()
        : CDAPacket(FLPACKET_SERVER_SETGUIDEDTARGET), m_GuidedID(0), m_TargetID(0), m_TargetSubObjID(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerSetGuidedTargetPacket>(outPacket);
    }
    // TODO: semantic names; SendServerSetGuidedTarget's guidedID, targetID and
    // targetSubObjID (a word), in this order.
    unsigned int m_GuidedID;
    unsigned int m_TargetID;
    unsigned short m_TargetSubObjID;
};

// 0x4b FLPACKET_SERVER_SET_CAMERA. RC 06b4b680 / ctor 06b4b6c0, RS 06be61a0 / 06be61e0.
// The ctor zeroes m_Position, seeds the identity quaternion (w = 1.0f) and leaves the two
// trailing floats. Wire: m_Position (one 12-byte reservation), m_Orientation (one 16-byte
// reservation), both raw; then the two floats (x87 on encode, raw on decode).
class CServerSetCameraPacket : public CDAPacket {
public:
    CServerSetCameraPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerSetCameraPacket>(outPacket);
    }
    Vector m_Position;              // +0x20
    Quaternion m_Orientation;       // +0x2c
    float m_Fov;                    // +0x3c  pub::Player::SetCamera fov
    float m_Aspect;                 // +0x40  pub::Player::SetCamera aspect
};

// 0x51 FLPACKET_SERVER_USE_ITEM. RC 06b4cda0 / ctor 06b4cde0, RS 06be79a0 / 06be79e0;
// the ctor zeroes all three fields. The argument is PayloadServerUseItem
// (IClientArgs.h). Wire: dword, word, word.
class CServerUseItemPacket : public CDAPacket {
public:
    CServerUseItemPacket() : CDAPacket(FLPACKET_SERVER_USE_ITEM), m_ObjectID(0), m_EquipID(0), m_Count(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerUseItemPacket>(outPacket);
    }
    unsigned int m_ObjectID;        // +0x20
    unsigned short m_EquipID;       // +0x24
    unsigned short m_Count;         // +0x26
};

// 0x53 FLPACKET_SERVER_FORMATION_UPDATE. RC 06b4cfd0 / ctor 06b4d010, RS 06be7bf0 /
// 06be7c30; the ctor zeroes all four dwords. Wire: dword, then m_Offset as one raw
// 12-byte reservation.
class CServerFormationUpdatePacket : public CDAPacket {
public:
    CServerFormationUpdatePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerFormationUpdatePacket>(outPacket);
    }
    unsigned int m_LeaderID;        // +0x20  SendServerFormationUpdate leaderID
    Vector m_Offset;                // +0x24  SendServerFormationUpdate offset
};

// 0x55 FLPACKET_SERVER_OBJECTCARGOUPDATE. RC 06b4d120 / ctor 06b4d160, RS 06be7d60 /
// 06be7da0. Carries one EquipDesc: ctor +0x20/+0x24/+0x28 = 0, m_Count = 1, m_Status =
// 1.0f, m_Mission = 0. Wire: dword, dword, word, word, float (x87 on encode, raw on
// decode), byte.
class CServerObjectCargoUpdatePacket : public CDAPacket {
public:
    CServerObjectCargoUpdatePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerObjectCargoUpdatePacket>(outPacket);
    }
    unsigned int m_ObjectID;        // +0x20  SendServerObjectCargoUpdate objectID
    unsigned int m_ArchID;          // +0x24  EquipDesc::m_ArchID
    unsigned short m_EquipID;       // +0x28  EquipDesc::Id
    unsigned short m_Count;         // +0x2a  low word of EquipDesc::Count
    float m_Status;                 // +0x2c  EquipDesc::Health
    unsigned char m_Mission;       // +0x30  EquipDesc::bMission, raw byte
};

// 0x57 FLPACKET_SERVER_SET_MUSIC. RC 06b4d260 / ctor 06b4d2a0, RS 06be7ea0 / 06be7ee0;
// the ctor writes no payload field. Wire: four dwords, byte, float (x87 on encode, raw
// on decode). The six values are SendServerSetMusic's arguments after clientID (Server: the
// Tryptich fields).
class CServerSetMusicPacket : public CDAPacket {
public:
    CServerSetMusicPacket() : CDAPacket(FLPACKET_SERVER_SET_MUSIC) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerSetMusicPacket>(outPacket);
    }
    // TODO: semantic names of the Tryptich fields.
    unsigned int m_SpaceMusic;
    unsigned int m_DangerMusic;
    unsigned int m_BattleMusic;
    unsigned int m_OverrideMusic;
    unsigned char m_NoLoop;
    float m_Fade;
};

// 0x4d FLPACKET_SERVER_LOADHINT. RC 06b4abf0 / ctor 06b4ac30 / deleting dtor
// 06b43820 (body 06b42f00), RS 06be5710 / 06be5750 / 06bdc510 (body 06bdbc10). Carries
// one serialized BaseHint: the ctor zeroes all three fields, the destructor frees a
// non-null block and clears the pointer. Wire: m_Size, m_Kind, then m_Size bytes.
class CServerLoadHintPacket : public CDAPacket {
public:
    CServerLoadHintPacket() : CDAPacket(FLPACKET_SERVER_LOADHINT), m_Data(nullptr), m_Size(0), m_Kind(0) {}
    ~CServerLoadHintPacket() override;
    CServerLoadHintPacket(const CServerLoadHintPacket&) = delete;
    CServerLoadHintPacket& operator=(const CServerLoadHintPacket&) = delete;
    void SetData(const unsigned char* inData, unsigned int inSize);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int inSize,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerLoadHintPacket>(outPacket);
    }
    unsigned char* m_Data;          // +0x20  owned, operator new / operator delete
    unsigned int m_Size;            // +0x24
    unsigned int m_Kind;            // +0x28  BaseHint::Kind
};

// 0x4e FLPACKET_SERVER_SETDIRECTIVE. RC 06b4ac60 / ctor 06b4aca0 / deleting dtor
// 06b4ad70, RS 06be5780 / 06be57c0 / 06be5890. Carries one PayloadServerSetDirective at
// +0x20. The ctor seeds it as Server's default construction does (+0x18 = -1, +0x40 = 3,
// every other field 0) and leaves +0x00 and the padding bytes. Wire: the 0x94-byte record
// as one reservation, written and read field by field, so the padding bytes +0x09..+0x0b
// and +0x91..+0x93 are never touched on either side.
class CServerSetDirectivePacket : public CDAPacket {
public:
    CServerSetDirectivePacket();
    void SetDirective(const PayloadServerSetDirective& source);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerSetDirectivePacket>(outPacket);
    }
    PayloadServerSetDirective m_Directive; // +0x20
};

// 0x52 FLPACKET_SERVER_PLAYERLIST. RC 06b4cee0 / ctor 06b4cf20 / deleting dtor
// 06b466d0 (body 06b466a0), RS 06be7ae0 / 06be7b20 / 06be7b60 (body 06bf9f40). One
// packet type for IClient slots 110 (m_Kind 1), 111 (m_Kind 2) and 112 (m_Kind 0); the ctor
// seeds m_Kind 3, which the receiver ignores. m_Name is a CRT heap string (_wcsdup by the
// setter, malloc by the decoder, free by the setter and the destructor). Wire: m_Kind,
// m_PlayerID, the byte +0x2c, a byte count of wide characters (terminator included, 0 for
// no name), then those characters.
class CServerPlayerListPacket : public CDAPacket {
public:
    CServerPlayerListPacket()
        : CDAPacket(FLPACKET_SERVER_PLAYERLIST), m_Kind(PLAYER_LIST_KIND_NONE), m_Name(nullptr), m_PlayerID(0), m_AlreadyPresent(0) {}
    ~CServerPlayerListPacket() override;
    CServerPlayerListPacket(const CServerPlayerListPacket&) = delete;
    CServerPlayerListPacket& operator=(const CServerPlayerListPacket&) = delete;
    void SetEntry(const wchar_t* inName, unsigned int inPlayerID);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerPlayerListPacket>(outPacket);
    }
    unsigned int m_Kind;            // +0x20  PLAYER_LIST_KIND_* (IClientArgs.h): 0 clear
                                  //        (SendServerPlayerListClear), 1 entry
                                  //        (SendServerPlayerListAdd), 2 drop (SendServerPlayerListRemove)
    wchar_t* m_Name;                // +0x24  owned, CRT heap
    unsigned int m_PlayerID;        // +0x28
    // TODO: meaning. SendServerPlayerListAdd's alreadyPresent byte; Server passes 1 for players already present and 0
    // for the newcomer, the client tests it against zero. Raw byte here, SETNZ on receive.
    unsigned char m_AlreadyPresent;     // +0x2c
};

// 0x48 FLPACKET_SERVER_SETCOLLISIONGROUPS. RC 06b4ca50 / ctor 06b4ca90 / deleting
// dtor 06b4cb10 (body 06b4cb30), RS 06be7650 / 06be7690 / 06be7710. Holds a
// std::list<CollisionGroupDesc> at +0x20 (VC6: allocator byte +0x20, head +0x24, size
// +0x28; the port's list has its own layout). Wire (helpers RC 06b3a180 / 06b3a230, RS
// 06bda4e0 / 06bda590): the low word of the size, then per node the u16 Id and the float
// Health (x87 on encode, raw on decode).
class CServerSetCollisionGroupsPacket : public CDAPacket {
public:
    CServerSetCollisionGroupsPacket() : CDAPacket(FLPACKET_SERVER_SETCOLLISIONGROUPS) {}
    void SetGroups(const std::list<CollisionGroupDesc>& source);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerSetCollisionGroupsPacket>(outPacket);
    }
    std::list<CollisionGroupDesc> m_Groups; // +0x20
};

// The text ids the game's comm record holds (freelancer.exe ClientSendComm, 0053c044).
constexpr int RPC_COMM_TEXT_ID_SLOTS = 16;

// 0x4f FLPACKET_SERVER_SENDCOMM. RC factory 06b4ccd0 / ctor 06b4cd10 / deleting dtor
// 06b4cd50 (body 06b4cd70), RS 06be78d0 / 06be7910 / 06be7950 (body 06be7970); RC and RS are
// identical except where Decode says so. Size 0x78, every field at its retail offset: the
// accessory loop of the sender runs past m_Body.m_AccessoryIDs when the count exceeds 8 and lands
// on the members that follow, as retail's does; the decoder fails such a count. The ctor
// zeroes the four part ids, the accessory count and the owned array pointer and sets +0x74 to
// 1; the rest is left as operator new leaves it. Wire: three dwords, the byte +0x74; when it
// is not 0 the part ids 0 and 1, the accessory count as a byte and that many accessory ids;
// then +0x60, the signed byte count +0x68 and that many dwords of the owned array, the low
// word of +0x6c, and +0x70 quantized to one byte (x0.1f x255, truncated; expanded x2/51).
class CServerSendCommPacket : public CDAPacket {
public:
    CServerSendCommPacket();
    ~CServerSendCommPacket() override;
    CServerSendCommPacket(const CServerSendCommPacket&) = delete;
    CServerSendCommPacket& operator=(const CServerSendCommPacket&) = delete;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerSendCommPacket>(outPacket);
    }
    // TODO: semantic names. SendServerSendComm's senderID, receiverID, voiceID in this order.
    unsigned int m_SenderID;      // +0x20
    unsigned int m_ReceiverID;      // +0x24
    unsigned int m_VoiceID;      // +0x28
    Costume m_Body;                 // +0x2c  SendServerSendComm commCostume (13 dwords by value)
    unsigned int m_CaptionIDs;      // +0x60  SendServerSendComm captionIDs
    unsigned int* m_TextIDs;     // +0x64  owned array (operator new / operator delete), textIDs
    signed char m_TextCount;       // +0x68  its count, signed (MOVSX everywhere), textCount
    unsigned int m_PermutationIDs;      // +0x6c  permutationIDs; the wire carries the low word
    float m_Duration;             // +0x70  duration; one quantized byte on the wire
    // TODO: meaning. receiverIsOwnShip's byte, raw; the codec sends the costume only when it is not 0.
    unsigned char m_ReceiverIsOwnShip;     // +0x74
};
static_assert(sizeof(CServerSendCommPacket) == 0x78, "SERVER 0x4f size 0x78");

// 0x54 FLPACKET_SERVER_MISCOBJUPDATE. RC factory 06b4d070 / ctor 06b4d0b0 / deleting
// dtor 06b45810 (body 06b457a0), RS 06be7c90 / 06be7cd0 / 06be7d40 (body 06bfa600). One packet
// type for the eight IClient slots 113..120; each sender sets one or two flag bits through the
// setters below (RC 06b45830..06b45a60). The ctor zeroes m_Flags and every scalar, sets
// m_Affiliation to -1 and leaves the string and the vector empty. VC6 layout: wstring +0x40
// (_Ptr +0x44, _Len +0x48), +0x50 (ctor 0, never coded), vector +0x58 (_First +0x5c), byte
// +0x68; the port's std containers have their own layout, so only the scalar offsets before
// +0x40 are retail's. Wire: m_Flags, then per set bit in this order: 0x08 +0x28, 0x04 +0x24,
// 0x01 +0x34, 0x02 +0x38 and +0x3c, 0x10 the text (low word of its length, then that many
// wide characters), 0x20 +0x54, 0x40 the word +0x2c, 0x80 +0x30, 0x100 the byte +0x68 then
// every element of the vector.
class CServerMiscObjUpdatePacket : public CDAPacket {
public:
    CServerMiscObjUpdatePacket();
    void SetObjectID(unsigned int value);
    void SetPlayerID(unsigned int value);
    void SetAffiliation(unsigned int value);
    void SetGroupID(unsigned int value);
    void SetMission(unsigned int inMissionID, unsigned int inMissionSetBy);
    void SetText(const std::wstring& source);
    void SetSystemID(unsigned int value);
    void SetRank(unsigned short value);
    void AddID(unsigned int id);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerMiscObjUpdatePacket>(outPacket);
    }
    unsigned short m_Flags;         // +0x20  (0x100 is bit 0 of the byte +0x21)
    // TODO: semantic names; the flag bit that carries each field is proven.
    unsigned int m_PlayerID;      // +0x24  0x04 (Rank/PlayerGroup/System playerID)
    unsigned int m_ObjectID;      // +0x28  0x08 (ObjectGroup/Affiliation objectID)
    unsigned short m_Rank;    // +0x2c  0x40 (Rank rank)
    unsigned int m_SystemID;      // +0x30  0x80 (System systemID)
    unsigned int m_GroupID;      // +0x34  0x01 (ObjectGroup/PlayerGroup groupID)
    unsigned int m_MissionID;      // +0x38  0x02 (Mission missionID)
    unsigned int m_MissionSetBy;      // +0x3c  0x02 (Mission missionSetBy)
    std::wstring m_Text;            // VC6 +0x40, 0x10 (Motd)
    unsigned int Field_0x50;      // VC6 +0x50, ctor 0; no coder or setter touches it
    unsigned int m_Affiliation;      // VC6 +0x54, 0x20 (Affiliation affiliation); ctor -1
    std::vector<unsigned int> m_IDs; // VC6 +0x58, 0x100 (Formation memberIDs)
    // (names: IClient::SendServerMiscObjUpdate<Name> and its parameter)
    unsigned char m_IDCount;        // VC6 +0x68, the low byte of the vector size
};

// 0x42 FLPACKET_SERVER_CREATESOLAR. RC factory 06b4c7d0 / ctor 06b4c810 / deleting
// dtor 06b4c900 (body 06b4c920), RS 06be73d0 / 06be7410 / 06be7500 (body 06be7520); RC and
// RS are instruction-identical apart from helper and constant addresses. The create-object
// block +0x20..+0x9b is shared with 0x04 CREATESHIP (RPCServerCreateObjectFields).
// The ctor builds the block, zeroes the two bytes and the two name blocks and leaves +0xb0 /
// +0xb4; the destructor frees m_NameB, then m_NameA, then the block's members. Wire: the block,
// the two bytes, and outside single player m_Affiliation, m_Attitude as one 127-scaled byte, and
// the two flattened FmtStr names as length-prefixed blocks. Both ends test SinglePlayer() of
// their own process.
class CServerCreateSolarPacket : public CDAPacket {
public:
    CServerCreateSolarPacket();
    ~CServerCreateSolarPacket() override;
    CServerCreateSolarPacket(const CServerCreateSolarPacket&) = delete;
    CServerCreateSolarPacket& operator=(const CServerCreateSolarPacket&) = delete;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerCreateSolarPacket>(outPacket);
    }
    RPCServerCreateObjectFields m_Object; // +0x20..+0x9b
    unsigned char m_Destructible;     // +0x9c  <- CSolarCreateInfo::bDestructible
    unsigned char m_MarkedBy;      // +0x9d  <- CEqObjCreateInfo::bMarkedBy (+0xa8), raw byte
    unsigned int m_NameASize;       // +0xa0  Reputation::Vibe::GetName's first FmtStr, flattened
    unsigned char* m_NameA;         // +0xa4  owned, operator new / operator delete
    unsigned int m_NameBSize;       // +0xa8  its second FmtStr, flattened
    unsigned char* m_NameB;         // +0xac  owned
    unsigned int m_Affiliation;     // +0xb0  Reputation::Vibe::GetAffiliation out-parameter
    float m_Attitude;               // +0xb4  Reputation::Vibe::AttitudeTowards out-parameter
};

// ===== end SERVER 0x40..0x5b =====
