// The server packet classes of ids 0x40..0x5b (defined in ServerChannelCodecs40To5B.cpp).
//
// Not standalone: included at the end of ServerChannelCodecs.h, whose includes and
// declarations it relies on.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#pragma once

#include "ServerChannelCodecs.h"

// ===== SERVER 0x40..0x5b =====
// SERVER classes of 0x40..0x5b shared by both remote DLLs, with the same layouts,
// constructors and wire bodies; a body that differs between the DLLs says so at its
// definition. Constructors write exactly what the original constructors write; the rest
// stays as the original leaves it.

// One-scalar and empty bodies. Encode: header, one reserved field, end, stats.
// 0x40 SETMISSIONFAILURES: the constructor leaves the value unset.
using CServerSetMissionFailuresPacket = CScalarPacket<FLPACKET_SERVER_SETMISSIONFAILURES, unsigned int, false>;
// 0x43 SET_STORY_CUE: the constructor leaves the value unset.
using CServerSetStoryCuePacket = CScalarPacket<FLPACKET_SERVER_SET_STORY_CUE, unsigned int, false>;
// 0x56 SENDNNMESSAGE: the constructor zeroes the value.
using CServerSendNNMessagePacket = CScalarPacket<FLPACKET_SERVER_SENDNNMESSAGE, unsigned int, true>;
// 0x59 PLAY_SOUND_EFFECT: the constructor leaves the value unset.
using CServerPlaySoundEffectPacket = CScalarPacket<FLPACKET_SERVER_PLAY_SOUND_EFFECT, unsigned int, false>;
// 0x5a GFMISSIONVENDORWHYEMPTY: one byte, unset.
using CServerGFMissionVendorWhyEmptyPacket = CScalarPacket<FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY, unsigned char, false>;
// 0x5b MISSIONSAVEA: the constructor leaves the value unset.
using CServerMissionSaveAPacket = CScalarPacket<FLPACKET_SERVER_MISSIONSAVEA, unsigned int, false>;
// 0x49 SETHULLSTATUS: one float; the constructor zeroes it.
using CSetHullStatusPacket = CScalarPacket<FLPACKET_SERVER_SETHULLSTATUS, float>;
// 0x4c REVERT_CAMERA: header only.
using CServerRevertCameraPacket = CEmptyPacket<FLPACKET_SERVER_REVERT_CAMERA>;
// 0x58 CANCEL_MUSIC: header only.
using CServerCancelMusicPacket = CEmptyPacket<FLPACKET_SERVER_CANCEL_MUSIC>;

// 0x41 FLPACKET_SERVER_BURNFUSE. The argument is ServerBurnFuseInfo (IClientArgs.h). Wire:
// three dwords, word, two floats (moved as floats on encode, raw on decode), byte.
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
    unsigned int SourceID;
    unsigned int ObjectID;
    unsigned int FuseID;
    unsigned short SubObjID;    // constructor: SUBOBJ_ID_NONE
    float AtT;
    float Lifetime;             // constructor: -1.0f
    unsigned char Lit;         // raw byte
};

// 0x44 FLPACKET_SERVER_REQUEST_RETURNED: the constructor writes no payload field. Wire:
// dword and three bytes (7 bytes).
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
    unsigned int ObjectID;        // SendServerRequestReturned shipID (Server: the requesting object's id)
    unsigned char RequestType;    // low byte of the second argument; the receiver zero-extends it
    unsigned char Response;       // low byte of the third argument; the receiver sign-extends it
    unsigned char DockPort;     // low byte of the fourth argument, sign-extended; meaning not known
};

// 0x45 FLPACKET_SERVER_SET_MISSION_MESSAGE. The constructor zeroes the block; the destructor
// releases it with operator delete. Wire: Type, then the flattened
// SetMissionMessageInfo::Text as a length-prefixed block.
class CServerSetMissionMessagePacket : public CDAPacket {
public:
    CServerSetMissionMessagePacket() : CDAPacket(FLPACKET_SERVER_SET_MISSION_MESSAGE), TextSize(0), TextData(nullptr) {}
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
    unsigned int TextSize;
    unsigned char* TextData;      // owned, operator new / operator delete
    unsigned int Type;            // SetMissionMessageInfo::Type; the constructor leaves it
};

// 0x46 FLPACKET_SERVER_MARKOBJ: the constructor writes no payload field. Wire: dword, byte.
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
    unsigned int ObjectID;        // pub::Player::MarkObj obj_id
    unsigned char MarkType;       // low byte of mark_type
};

// 0x47 FLPACKET_SERVER_CFGINTERFACENOTIFICATION: the constructor writes no payload field.
// Wire: NotifType, the byte Enable, then Param. The sender copies the byte raw; only the
// receiver normalizes it.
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
    unsigned int NotifType;
    unsigned int Param;
    unsigned char Enable;        // raw byte
};

// 0x4a FLPACKET_SERVER_SETGUIDEDTARGET: the constructor zeroes all three fields. Wire:
// dword, dword, word.
class CServerSetGuidedTargetPacket : public CDAPacket {
public:
    CServerSetGuidedTargetPacket()
        : CDAPacket(FLPACKET_SERVER_SETGUIDEDTARGET), GuidedID(0), TargetID(0), TargetSubObjID(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerSetGuidedTargetPacket>(outPacket);
    }
    // SendServerSetGuidedTarget's guidedID, targetID and targetSubObjID (a word), in this
    // order; the field names are not known.
    unsigned int GuidedID;
    unsigned int TargetID;
    unsigned short TargetSubObjID;
};

// 0x4b FLPACKET_SERVER_SET_CAMERA. The constructor zeroes Position, seeds the identity
// quaternion (w = 1.0f) and leaves the two trailing floats. Wire: Position (one 12-byte
// reservation), Orientation (one 16-byte reservation), both raw; then the two floats
// (moved as floats on encode, raw on decode).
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
    Vector Position;
    Quaternion Orientation;
    float Fov;                    // pub::Player::SetCamera fov
    float Aspect;                 // pub::Player::SetCamera aspect
};

// 0x51 FLPACKET_SERVER_USE_ITEM: the constructor zeroes all three fields. The argument is
// PayloadServerUseItem (IClientArgs.h). Wire: dword, word, word.
class CServerUseItemPacket : public CDAPacket {
public:
    CServerUseItemPacket() : CDAPacket(FLPACKET_SERVER_USE_ITEM), ObjectID(0), EquipID(0), Count(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerUseItemPacket>(outPacket);
    }
    unsigned int ObjectID;
    unsigned short EquipID;
    unsigned short Count;
};

// 0x53 FLPACKET_SERVER_FORMATION_UPDATE: the constructor zeroes all four dwords. Wire:
// dword, then Offset as one raw 12-byte reservation.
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
    unsigned int LeaderID;        // SendServerFormationUpdate leaderID
    Vector Offset;                // SendServerFormationUpdate offset
};

// 0x55 FLPACKET_SERVER_OBJECTCARGOUPDATE. Carries one EquipDesc: the constructor sets
// ObjectID, ArchID and EquipID to 0, Count = 1, Status = 1.0f, Mission = 0. Wire: dword,
// dword, word, word, float (moved as a float on encode, raw on decode), byte.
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
    unsigned int ObjectID;        // SendServerObjectCargoUpdate objectID
    unsigned int ArchID;          // EquipDesc::ArchID
    unsigned short EquipID;       // EquipDesc::ID
    unsigned short Count;         // low word of EquipDesc::Count
    float Status;                 // EquipDesc::Health
    unsigned char Mission;       // EquipDesc::Mission, raw byte
};

// 0x57 FLPACKET_SERVER_SET_MUSIC: the constructor writes no payload field. Wire: four
// dwords, byte, float (moved as a float on encode, raw on decode). The six values are
// SendServerSetMusic's arguments after clientID (Server: the Tryptich fields).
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
    // The fields of pub::Audio::Tryptich; NoLoop is its PlayOnce, Fade its fade time.
    unsigned int SpaceMusic;
    unsigned int DangerMusic;
    unsigned int BattleMusic;
    unsigned int OverrideMusic;
    unsigned char NoLoop;
    float Fade;
};

// 0x4d FLPACKET_SERVER_LOADHINT. Carries one serialized CBaseHint: the constructor zeroes
// all three fields, the destructor frees a non-null block and clears the pointer. Wire:
// Size, Kind, then Size bytes.
class CServerLoadHintPacket : public CDAPacket {
public:
    CServerLoadHintPacket() : CDAPacket(FLPACKET_SERVER_LOADHINT), Data(nullptr), Size(0), Kind(0) {}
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
    unsigned char* Data;          // owned, operator new / operator delete
    unsigned int Size;
    unsigned int Kind;            // the hint's kind
};

// 0x4e FLPACKET_SERVER_SETDIRECTIVE. Carries one PayloadServerSetDirective. The
// constructor seeds it as Server's default construction does (DockPortIndex = -1,
// GotoMode = 3, every other field 0) and leaves DirectiveKind and the padding bytes. Wire:
// the whole record as one reservation, written and read field by field, so the padding
// bytes are never touched on either side.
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
    PayloadServerSetDirective Directive;
};

// 0x52 FLPACKET_SERVER_PLAYERLIST. One packet type for SendServerPlayerListAdd (kind 1),
// SendServerPlayerListRemove (kind 2) and SendServerPlayerListClear (kind 0); the
// constructor seeds kind 3, which the receiver ignores. Name is a CRT heap string (_wcsdup
// by the setter, malloc by the decoder, free by the setter and the destructor). Wire: Kind,
// PlayerID, the byte AlreadyPresent, a byte count of wide characters (terminator included,
// 0 for no name), then those characters.
class CServerPlayerListPacket : public CDAPacket {
public:
    CServerPlayerListPacket()
        : CDAPacket(FLPACKET_SERVER_PLAYERLIST), Kind(PLAYER_LIST_KIND_NONE), Name(nullptr), PlayerID(0), AlreadyPresent(0) {}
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
    // PLAYER_LIST_KIND_* (IClientArgs.h): 0 clear (SendServerPlayerListClear), 1 entry
    // (SendServerPlayerListAdd), 2 drop (SendServerPlayerListRemove).
    unsigned int Kind;
    wchar_t* Name;                // owned, CRT heap
    unsigned int PlayerID;
    // SendServerPlayerListAdd's alreadyPresent byte: Server passes 1 when it lists a player
    // already present to a newcomer and 0 when it announces the newcomer; the client tests it
    // against zero. Raw byte here, made 0 or 1 on receive.
    unsigned char AlreadyPresent;
};

// 0x48 FLPACKET_SERVER_SETCOLLISIONGROUPS. Holds a std::list<CollisionGroupDesc> (with
// its own layout, not the original one). Wire (RPCWireEncodeCollisionGroups /
// RPCWireDecodeCollisionGroups): the low word of the size, then per node the u16 ID and
// the float Health (moved as a float on encode, raw on decode).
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
    std::list<CollisionGroupDesc> Groups;
};

// The text ids the game's comm record holds (ClientSendComm in freelancer.exe).
constexpr int RPC_COMM_TEXT_ID_SLOTS = 16;

// 0x4f FLPACKET_SERVER_SENDCOMM. The bodies are the same in both DLLs except where Decode
// says so. The sender copies at most 8 accessory ids (the original runs past
// Body.AccessoryIDs onto the members that follow when the count exceeds 8); the decoder
// fails such a count. The constructor zeroes the four part ids, the accessory count and
// TextIDs and sets ReceiverIsOwnShip to 1; the rest is left as operator new leaves it.
// Wire: three dwords, the byte ReceiverIsOwnShip; when it is not 0 the part ids 0 and 1,
// the accessory count as a byte and that many accessory ids; then CaptionIDs, the signed
// byte count TextCount and that many dwords of TextIDs, the low word of PermutationIDs,
// and Duration quantized to one byte (x0.1f x255, truncated; expanded x2/51).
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
    // SendServerSendComm's senderID, receiverID, voiceID in this order; the field names are
    // not known.
    unsigned int SenderID;
    unsigned int ReceiverID;
    unsigned int VoiceID;
    Costume Body;                 // SendServerSendComm commCostume (13 dwords by value)
    unsigned int CaptionIDs;      // SendServerSendComm captionIDs
    unsigned int* TextIDs;     // owned array (operator new / operator delete), textIDs
    signed char TextCount;       // its count, sign-extended everywhere, textCount
    unsigned int PermutationIDs;      // permutationIDs; the wire carries the low word
    float Duration;             // duration; one quantized byte on the wire
    // receiverIsOwnShip's byte, raw; the codec sends the costume only when it is not 0. Its
    // meaning is not known.
    unsigned char ReceiverIsOwnShip;
};

// 0x54 FLPACKET_SERVER_MISCOBJUPDATE. One packet type for the eight
// IClient::SendServerMiscObjUpdate senders; each sets one or two flag bits through the
// setters below. The constructor zeroes Flags and every scalar, sets Affiliation to -1 and
// leaves the string and the vector empty. Wire: Flags, then per set bit in this order:
// 0x08 ObjectID, 0x04 PlayerID, 0x01 GroupID, 0x02 MissionID and MissionSetBy, 0x10 Text
// (low word of its length, then that many wide characters), 0x20 Affiliation, 0x40 the
// word Rank, 0x80 SystemID, 0x100 the byte IDCount then every element of IDs.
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
    unsigned short Flags;         // 0x100 is bit 0 of the high byte
    // Each field is named after the parameter of the sender that sets its flag bit.
    unsigned int PlayerID;     // 0x04 (Rank/PlayerGroup/System playerID)
    unsigned int ObjectID;      // 0x08 (ObjectGroup/Affiliation objectID)
    unsigned short Rank;    // 0x40 (Rank rank)
    unsigned int SystemID;      // 0x80 (System systemID)
    unsigned int GroupID;      // 0x01 (ObjectGroup/PlayerGroup groupID)
    unsigned int MissionID;      // 0x02 (Mission missionID)
    unsigned int MissionSetBy;      // 0x02 (Mission missionSetBy)
    std::wstring Text;            // 0x10 (Motd)
    unsigned int Field_0x50;      // constructor 0; no coder or setter touches it
    unsigned int Affiliation;      // 0x20 (Affiliation affiliation); constructor -1
    std::vector<unsigned int> IDs; // 0x100 (Formation memberIDs)
    // (names: IClient::SendServerMiscObjUpdate<Name> and its parameter)
    unsigned char IDCount;        // the low byte of the vector size
};

// 0x42 FLPACKET_SERVER_CREATESOLAR. The bodies are the same in both DLLs. The create-object
// block Object is shared with 0x04 CREATESHIP (RPCServerCreateObjectFields). The
// constructor builds the block, zeroes the two bytes and the two name blocks and leaves
// Affiliation and Attitude; the destructor frees NameB, then NameA, then the block's
// members. Wire: the block, the two bytes, and outside single player Affiliation, Attitude
// as one 127-scaled byte, and the two flattened FmtStr names as length-prefixed blocks.
// Both ends test SinglePlayer() of their own process.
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
    RPCServerCreateObjectFields Object;
    unsigned char Destructible;     // <- CSolarCreateInfo::Destructible
    unsigned char MarkedBy;      // <- CEqObjCreateInfo::MarkedBy, raw byte
    unsigned int NameASize;       // Reputation::Vibe::GetName's first FmtStr, flattened
    unsigned char* NameA;         // owned, operator new / operator delete
    unsigned int NameBSize;       // its second FmtStr, flattened
    unsigned char* NameB;         // owned
    unsigned int Affiliation;     // Reputation::Vibe::GetAffiliation out-parameter
    float Attitude;               // Reputation::Vibe::AttitudeTowards out-parameter
};

// ===== end SERVER 0x40..0x5b =====
