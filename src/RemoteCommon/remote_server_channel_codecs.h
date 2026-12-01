// The server packets' part of the wire codec: the registration of the server packets and the
// helpers shared by the packets of the two remote DLLs.
//
// Compiled separately into RemoteClient.dll and remoteserver.dll; legacy packet bodies remain
// module-specific. The create-object block shared by CREATESHIP and CREATESOLAR and the quantizers
// are described below.
//
// Retail: RemoteClient.dll and remoteserver.dll.

#pragma once

#include "remote_packet_codecs.h"
#include "../include/common_misc.h"
#include <cstring>
#include <iostream>
#include <list>
#include <string>
#include <vector>

// Registers the server packet types; compiled into both remote DLLs.
int RPCRegisterServerPackets(CPacketFactory* packetFactory);

// ===== shared SERVER helpers =====
struct FmtStr;

// A float moved through the x87 stack (FLD dword / FSTP dword), as retail SERVER
// senders, encoders and receivers do for float fields: bit-exact except that a
// signaling NaN is quietened.
inline void RPCServerX87CopyFloat(float* destination, const float* source) {
    __asm {
        mov eax, source
        mov edx, destination
        fld dword ptr [eax]
        fstp dword ptr [edx]
    }
}

// The length-prefixed block decoder (RC 06b4eb30 / RS 06bec240) and the FmtStr flattened
// size (RC 06b347e0) are remote_packet_codecs.h's RPCWireDecodeOwnedBlock and
// RPCGetFlattenedFmtStrSize.

// Attitude component quantizer: FLD float, FMUL double 127.0, MSVCRT _ftol (truncating
// 64-bit conversion), low byte. Expand is MOVSX byte, FILD dword, FMUL double 1/127,
// FSTP float. Used by 0x37 CREATEGUIDED; same constants as COMMON UPDATEOBJECT.
unsigned char RPCServerQuantize127(const float* value);
void RPCServerExpand127(unsigned char encoded, float* value);

// --- create-object block: 0x04 CREATESHIP and 0x42 CREATESOLAR ---
// Both packets carry the same block at packet+0x20..+0x9b, built by the inlined base
// constructor (RS 06be5340 for 0x04: +0x20..+0x2c, the +0x30 costume (06be5480), +0x48..
// +0x54, the +0x58 quaternion (06bde8d0), +0x68/+0x6c/+0x70, then Common's
// list<CollisionGroupDesc> ctor at +0x74 and DamageList() at +0x80) and torn down by the
// base part of the destructor (RS 06bf0c79..06bf0d36): the DamageList, the collision
// list, the equipment handle (06bdc790), then the costume's id array.
#include "remote_equipment_codecs.h" // CRPCServerEquipHandle (+0x70)
#include "../include/common_archetype.h"    // CollisionGroupDesc (+0x74)

struct CEqObjCreateInfo;

// packet+0x30..+0x47, the costume sub-object (EH state 1 of the packet constructor).
// RS 06be5480 zeroes the six dwords; the destructor frees a non-null id array
// (RS 06bf0d27..06bf0d31).
struct CRPCServerCreateObjectCostume {
    CRPCServerCreateObjectCostume()
        : m_Head(0), m_Body(0), m_LeftHand(0), m_RightHand(0), m_Count(0), m_IDs(nullptr) {}
    ~CRPCServerCreateObjectCostume() {
        if (m_IDs != nullptr) ::operator delete(m_IDs);
    }
    CRPCServerCreateObjectCostume(const CRPCServerCreateObjectCostume&) = delete;
    CRPCServerCreateObjectCostume& operator=(const CRPCServerCreateObjectCostume&) = delete;

    unsigned int m_Head;      // +0x30 <- CEqObjCreateInfo::CostumeHead (+0x14)
    unsigned int m_Body;      // +0x34 <- CostumeBody (+0x18)
    unsigned int m_LeftHand;  // +0x38 <- CostumeLeftHand (+0x1c); never on the wire
    unsigned int m_RightHand; // +0x3c <- CostumeRightHand (+0x20); never on the wire
    int m_Count;              // +0x40 <- CostumeAccessoryCount (+0x44)
    unsigned int* m_IDs;      // +0x44 operator new(m_Count * 4), CostumeAccessory copies
};

// packet+0x20..+0x9b. Member order is retail's; the containers are this toolchain's
// (no retail ABI).
struct CRPCServerCreateObjectFields {
    CRPCServerCreateObjectFields();
    CRPCServerCreateObjectFields(const CRPCServerCreateObjectFields&) = delete;
    CRPCServerCreateObjectFields& operator=(const CRPCServerCreateObjectFields&) = delete;

    unsigned int m_ObjID;                 // +0x20 <- CEqObjCreateInfo::ObjId (+0x04)
    unsigned int m_ArchetypeID;           // +0x24 <- ArchetypeNickname (+0x08)
    unsigned int m_DockingBaseID;         // +0x28 <- DockingBaseId (+0x0c)
    int m_VibeGroupID;                    // +0x2c <- VibeGroupId (+0x10)
    CRPCServerCreateObjectCostume m_Costume; // +0x30
    unsigned int m_VoiceID;               // +0x48 <- VoiceId (+0x48)
    Vector m_Position;                    // +0x4c <- Position (+0x4c)
    Quaternion m_Orientation;             // +0x58 <- Orientation (+0x58), w first
    int m_HitPts;                         // +0x68 <- HitPts (+0x68), FILD on encode
    unsigned int m_LoadoutID;            // +0x6c <- LoadoutId; travels only in SP
    CRPCServerEquipHandle m_Equipment;    // +0x70 <- Equipment (+0x70) as wire records
    std::list<CollisionGroupDesc> m_CollisionGroups; // +0x74 <- CollisionGroups (+0x80)
    DamageList m_Damage;                  // +0x80 <- Damage (+0x8c); list travels only in SP
};

// RC 06b50e50 / RS 06c08640 (instruction-identical) and RC 06b51750 / RS 06c08f40
// (the RC decoder checks the id array and a hardpoint text run before it allocates
// them, and returns 5 when that allocation fails; the port follows RC). Called by each
// packet's Encode / Decode right after its header on the packet's own marshal scratch;
// retail ignores the return and lets the sticky error stop the packet's next field.
// Encode returns 0 or 0x16, Decode 0 or the stream error (5 on an allocation failure).
unsigned int RPCServerCreateObjectEncode(CDAPacket& packet, CRPCWireStream& stream,
    const CRPCServerCreateObjectFields& fields);
unsigned int RPCServerCreateObjectDecode(CDAPacket& packet, CRPCWireStream& stream,
    CRPCServerCreateObjectFields& fields);
// RC 06b382f0 (__cdecl, info then packet): the senders' copy of the create info into
// the block (SendServerCreateSolar 06b34c93, SendServerCreateShip 06b34f13). Called by
// RemoteClient only.
void RPCServerCreateObjectFill(const CEqObjCreateInfo* info,
    CRPCServerCreateObjectFields* fields);
// RS 06bd52a0 (__cdecl, packet then info): the receivers' copy of the block into the
// case's static create info (case 04 06bd211f, case 42 06bd2e7b). Called by RemoteServer
// only.
void RPCServerCreateObjectRead(const CRPCServerCreateObjectFields* fields,
    CEqObjCreateInfo* info);
// RC 06b4fee0 / RS 06bed590: fills the hardpoint dictionary the create-object codec
// uses (names -> codes 1..42). Retail calls it once, at the end of the packet
// packet factory's construction (RC 06b3b087, RS 06be1357).
void RPCServerBuildHardpointDictionary();
// ===== end shared SERVER helpers =====

// These two aliases and their registered factories use exactly the types consumed
// by OnConnect and CClientImpl::SendServerLoginResponse.
using CPacketServerConnectResponse = CConnectResponsePacket;

using CPacketServerLoginResponse = CLoginResponsePacket;

// ===== SERVER 0x01..0x1f =====
// Native SERVER classes shared by both remote DLLs; RC and RS bodies are identical.
// Field names are payload-relative where the meaning is
// not proven. Constructors initialize exactly what the native constructors write.

// 0x05 FLPACKET_SERVER_DAMAGEOBJECT. RC factory 06b4a350 / ctor 06b4a390 / dtor
// 06b3ecb0, RS 06be4e50 / 06be4e90 / 06bdb980 (body 06bdb200); operator new(0x40).
// The ctor leaves +0x20 unset and builds Common's DamageList in place at +0x24 (list
// dummy, size, byte +0x30, dwords +0x34/+0x38/+0x3c zeroed): DamageList(). The
// destructor tears that list down: ~DamageList(). Codecs RC 06b3e780 / 06b3e9c0 =
// RS 06bdb450 / 06bdb690 (instruction-identical to rpclocal 06d90480 / 06d906c0).
// Wire: dword m_ObjectID, byte bDestroyed, dword Cause, dword InflictorId, word entry
// count, then per entry word SubObjId, byte Fate, float HitPts. InflictorOwner
// (+0x3c) never travels.
class CDAPDamageSpaceObj : public CDAPacket {
public:
    CDAPDamageSpaceObj() : CDAPacket(FLPACKET_SERVER_DAMAGEOBJECT) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CDAPDamageSpaceObj>(outPacket);
    }
    // RC 06b3e690 (sender helper, packet <- Source) and RS 06bdb260 (receiver helper,
    // Dest <- packet, returns 0): both are DamageList::operator= inlined (list
    // overwrite/insert/erase, then the byte and three dwords of the tail).
    unsigned int m_ObjectID; // +0x20, IClient::SendServerDamageObject's objectID
    DamageList m_Damage;     // +0x24
};

// 0x06 FLPACKET_SERVER_DESTROYOBJECT. RC factory 06b4a610 / ctor 06b4a650,
// RS 06be5110 / 06be5150; both ctors zero the two fields. Wire: dword, byte.
class CServerDestroyObjectPacket : public CDAPacket {
public:
    CServerDestroyObjectPacket() : CDAPacket(FLPACKET_SERVER_DESTROYOBJECT), m_ObjectID(0), m_DestroyType(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerDestroyObjectPacket>(outPacket);
    }
    unsigned int m_ObjectID;
    unsigned char m_DestroyType;  // 0 = vanish / out-of-range, 1 = destroyed
};

// 0x07 FLPACKET_SERVER_LAUNCH. RC 06b4b2a0 / ctor 06b4b2e0, RS 06be5dc0 / 06be5e00.
// The ctor leaves the three leading dwords unset, zeroes m_Position and seeds the
// identity quaternion {w=1,0,0,0}. Wire: three dwords, m_Position (one 12-byte
// reservation), m_Orientation (one 16-byte reservation), all integer copies.
class CServerLaunchPacket : public CDAPacket {
public:
    CServerLaunchPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerLaunchPacket>(outPacket);
    }
    unsigned int m_ShipID;
    unsigned int m_LaunchObjID;
    unsigned int m_LaunchPosIndex;
    Vector m_Position;
    Quaternion m_Orientation;
};

// 0x08 FLPACKET_SERVER_CHARSELECTVERIFIED. RC 06b4b9d0 / ctor 06b4ba10, RS 06be6510 /
// 06be6550; the ctor writes no payload field. Wire: dword, then the double moved
// through the x87 stack on encode (FLD/FSTP qword) and by two integer dwords on decode.
class CServerCharSelectVerifiedPacket : public CDAPacket {
public:
    CServerCharSelectVerifiedPacket() : CDAPacket(FLPACKET_SERVER_CHARSELECTVERIFIED) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerCharSelectVerifiedPacket>(outPacket);
    }
    unsigned int m_RepInstance; // Dump label "RepInstance"
    double m_Time;              // Dump label "time"
};

// 0x0a FLPACKET_SERVER_ACTIVATEOBJECT. RC 06b4a570 / ctor 06b4a5b0, RS 06be5070 /
// 06be50b0; the ctor writes no payload field. Wire: dword, raw byte, dword (9 bytes).
class CServerActivateObjectPacket : public CDAPacket {
public:
    CServerActivateObjectPacket() : CDAPacket(FLPACKET_SERVER_ACTIVATEOBJECT) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerActivateObjectPacket>(outPacket);
    }
    unsigned int m_ObjectID;
    unsigned char m_Activate; // Raw native byte, never normalized.
    unsigned int m_ActivateParam; // Activate-state index (rpc_iclient_args.h).
};

// 0x0b FLPACKET_SERVER_LAND: RC 06b4b140 / ctor 06b4b180, RS 06be5c60 / 06be5ca0;
// three dwords, ctor writes none of them.
using CServerLandPacket = CDwordTriplePacket<FLPACKET_SERVER_LAND>;
// 0x0d FLPACKET_SERVER_SETSTARTROOM: RC 06b4be00 / ctor 06b4be40, RS 06be6960 /
// 06be69a0; two dwords, ctor writes neither.
using CServerSetStartRoomPacket = CDwordPairPacket<FLPACKET_SERVER_SETSTARTROOM>;

// Single-dword lists: the ctor writes no payload field; wire is one dword.
// 0x0e GFCOMPLETENEWSBROADCASTLIST RC 06b4bc20/06b4bc60, RS 06be6780/06be67c0.
using CServerGFCompleteNewsBroadcastListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST, unsigned int, false>;
// 0x0f GFCOMPLETECHARLIST RC 06b4bae0/06b4bb20, RS 06be6640/06be6680.
using CServerGFCompleteCharListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETECHARLIST, unsigned int, false>;
// 0x10 GFCOMPLETEMISSIONCOMPUTERLIST RC 06b4bb80/06b4bbc0, RS 06be66e0/06be6720.
using CServerGFCompleteMissionComputerListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST, unsigned int, false>;
// 0x11 GFCOMPLETESCRIPTBEHAVIORLIST RC 06b4bcc0/06b4bd00, RS 06be6820/06be6860.
using CServerGFCompleteScriptBehaviorListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST, unsigned int, false>;
// 0x13 GFCOMPLETEAMBIENTSCRIPTLIST RC 06b4bd60/06b4bda0, RS 06be68c0/06be6900.
using CServerGFCompleteAmbientScriptListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST, unsigned int, false>;

// Dword pairs: the ctor writes no payload field; wire is two dwords.
// 0x14 GFDESTROYNEWSBROADCAST RC 06b4bfe0/06b4c020, RS 06be6b40/06be6b80.
using CServerGFDestroyNewsBroadcastPacket = CDwordPairPacket<FLPACKET_SERVER_GFDESTROYNEWSBROADCAST>;
// 0x15 GFDESTROYCHARACTER RC 06b4bea0/06b4bee0, RS 06be6a00/06be6a40.
using CServerGFDestroyCharacterPacket = CDwordPairPacket<FLPACKET_SERVER_GFDESTROYCHARACTER>;
// 0x16 GFDESTROYMISSIONCOMPUTER RC 06b4bf40/06b4bf80, RS 06be6aa0/06be6ae0.
using CServerGFDestroyMissionComputerPacket = CDwordPairPacket<FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER>;
// 0x17 GFDESTROYSCRIPTBEHAVIOR RC 06b4c080/06b4c0c0, RS 06be6be0/06be6c20.
using CServerGFDestroyScriptBehaviorPacket = CDwordPairPacket<FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR>;
// 0x19 GFDESTROYAMBIENTSCRIPT RC 06b4c120/06b4c160, RS 06be6c80/06be6cc0.
using CServerGFDestroyAmbientScriptPacket = CDwordPairPacket<FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT>;

// Owned byte block {size, data} (1a/1d/1e: size +0x20, data +0x24; 1f: data +0x20,
// size +0x24, as its native ctor 06b4c350, set helper 06b3d490 and codecs 06b3d4d0 /
// 06b3d610 address them). The ctor zeroes both; the destructor frees a non-null data
// (RC 06b3d100). Wire: dword size, size bytes. Decode differs between the DLLs (see
// remote_server_channel_codecs.cpp).
unsigned int RPCServerBlobEncode(CDAPacket& packet, const unsigned int& size,
    const unsigned char* data, unsigned char** bufferHolder, unsigned int capacity,
    unsigned int* outLength);
unsigned int RPCServerBlobDecode(CDAPacket& packet, unsigned int& size,
    unsigned char*& data, const unsigned char* buffer, unsigned int inSize,
    unsigned int* outLength);

// Member order of the block; laid out at +0x20 right after CDAPacket.
template<bool dataFirst>
struct RPCServerBlobFields {
    unsigned int size;
    unsigned char* data;
};
template<>
struct RPCServerBlobFields<true> {
    unsigned char* data;
    unsigned int size;
};

template<unsigned int packetTypeID, bool dataFirst = false>
class CServerBlobPacket : public CDAPacket, public RPCServerBlobFields<dataFirst> {
public:
    CServerBlobPacket() : CDAPacket(packetTypeID) {
        this->size = 0;
        this->data = nullptr;
    }
    ~CServerBlobPacket() override {
        if (this->data != nullptr) ::operator delete(this->data);
    }
    // RC 06b3d130 / 06b3d490 / 06b3d9b0 / 06b3e200 (sender helpers): data =
    // operator new(inSize) without a null test, copy, then size = inSize. A previous
    // block is not released.
    void SetData(const void* inData, unsigned int inSize) {
        this->data = static_cast<unsigned char*>(::operator new(inSize, std::nothrow));
        std::memcpy(this->data, inData, inSize);
        this->size = inSize;
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        return RPCServerBlobEncode(*this, this->size, this->data, bufferHolder, capacity,
            outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int inSize,
        unsigned int* outLength) override {
        return RPCServerBlobDecode(*this, this->size, this->data, buffer, inSize, outLength);
    }
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerBlobPacket>(outPacket);
    }
};

// 0x1a GFSCRIPTBEHAVIOR RC 06b4c1c0/06b4c200 (E 06b3d170, D 06b3d2b0), RS 06be6d20/06be6d60.
using CServerGFScriptBehaviorPacket = CServerBlobPacket<FLPACKET_SERVER_GFSCRIPTBEHAVIOR>;
// 0x1d GFUPDATEMISSIONCOMPUTER RC 06b4c230/06b4c270, RS 06be6db0/06be6df0.
using CServerGFUpdateMissionComputerPacket = CServerBlobPacket<FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER>;
// 0x1e GFUPDATENEWSBROADCAST RC 06b4c2a0/06b4c2e0, RS 06be6e40/06be6e80.
using CServerGFUpdateNewsBroadcastPacket = CServerBlobPacket<FLPACKET_SERVER_GFUPDATENEWSBROADCAST>;
// 0x1f GFUPDATEAMBIENTSCRIPT RC 06b4c310/06b4c350, RS 06be6ed0/06be6f10.
using CServerGFUpdateAmbientScriptPacket = CServerBlobPacket<FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT, true>;
static_assert(sizeof(CServerGFScriptBehaviorPacket) == 0x28, "SERVER 0x1a size 0x28");
static_assert(sizeof(CServerGFUpdateAmbientScriptPacket) == 0x28, "SERVER 0x1f size 0x28");

// 0x04 FLPACKET_SERVER_CREATESHIP. RC factory 06b4a800 / ctor 06b4a840 / dtor 06b40320
// (body 06b3f820), RS 06be5300 / 06be5340 / 06be54a0 (body 06bf0c10), operator
// new(0xec); every pair is instruction-identical. Codecs RC 06b3f9b0 / 06b3fee0, RS
// 06bf0da0 / 06bf12d0 (the RC decoder checks the display-name run before it allocates
// it and returns 5 when that fails). Dump is the base no-op (RC 06b4ecc0 / RS 06bec3a0).
// The create-object block is followed by CShipCreateInfo's own tail.
class CServerCreateShipPacket : public CDAPacket {
public:
    // RS 06be5340: the block, then +0x9c..+0xe8 zeroed.
    CServerCreateShipPacket();
    // RS 06bf0c10: +0xdc (then cleared), +0xd4, +0xcc freed when non-null, then the
    // block's members.
    ~CServerCreateShipPacket() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerCreateShipPacket>(outPacket);
    }
    CRPCServerCreateObjectFields m_Object; // +0x20..+0x9b
    unsigned char m_UsingTradelane;       // +0x9c <- CShipCreateInfo::bUsingTradelane (+0xdc)
    Vector m_Velocity;                     // +0xa0 <- Velocity (+0xb8)
    Vector m_AngularVelocity;              // +0xac <- AngularVelocity (+0xc4); never on the wire
    float m_Throttle;                      // +0xb8 <- Throttle (+0xd0), 127-scale byte
    unsigned int m_OwnerPlayer;            // +0xbc <- OwnerPlayer (+0xac); low byte travels
    unsigned short m_GroupNameID;           // +0xc0 <- GroupNameId (+0xb0), low word
    unsigned char m_ReputationRank;        // +0xc2 <- ReputationRank (+0xb4), low byte
    unsigned short m_GroupID;           // +0xc4 <- GroupId (+0xd8), low word
    unsigned int m_NameASize;              // +0xc8 flattened FmtStr (Vibe::GetName name 1)
    unsigned char* m_NameA;                // +0xcc
    unsigned int m_NameBSize;              // +0xd0 flattened FmtStr (name 2)
    unsigned char* m_NameB;                // +0xd4
    int m_DisplayNameLength;               // +0xd8 wide characters, without the terminator
    wchar_t* m_DisplayName;                // +0xdc operator new(2 * length + 2)
    unsigned int m_Affiliation;            // +0xe0 Vibe::GetAffiliation
    float m_Attitude;                      // +0xe4 Vibe::AttitudeTowards, 127-scale byte
    unsigned char m_MarkedBy;             // +0xe8 <- bMarkedBy (+0xa8)

    // FUN_06b3f970. Defined in ClientImpl_serverchannel.cpp.
    void SetDisplayName(const wchar_t* name);
};

// ===== end SERVER 0x01..0x1f =====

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
// 0x4c REVERT_CAMERA       RC 06b4b730/06b4b770, RS 06be6250/06be6290; header only.
using CServerRevertCameraPacket = CEmptyPacket<FLPACKET_SERVER_REVERT_CAMERA>;
// 0x58 CANCEL_MUSIC        RC 06b4d300/06b4d340, RS 06be7f40/06be7f80; header only.
using CServerCancelMusicPacket = CEmptyPacket<FLPACKET_SERVER_CANCEL_MUSIC>;

// 0x41 FLPACKET_SERVER_BURNFUSE. RC 06b4c710 / ctor 06b4c750, RS 06be7310 / 06be7350.
// The argument is ServerBurnFuseInfo (rpc_iclient_args.h). Wire: three dwords, word,
// two floats (x87 on encode, raw on decode), byte.
class CServerBurnFusePacket : public CDAPacket {
public:
    CServerBurnFusePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerBurnFusePacket>(outPacket);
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
        return RPCWirePacketFactory<CServerRequestReturnedPacket>(outPacket);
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
        return RPCWirePacketFactory<CServerSetMissionMessagePacket>(outPacket);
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
        return RPCWirePacketFactory<CServerMarkObjPacket>(outPacket);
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
        return RPCWirePacketFactory<CServerCfgInterfaceNotificationPacket>(outPacket);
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
        return RPCWirePacketFactory<CServerSetGuidedTargetPacket>(outPacket);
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
        return RPCWirePacketFactory<CServerSetCameraPacket>(outPacket);
    }
    Vector m_Position;              // +0x20
    Quaternion m_Orientation;       // +0x2c
    float m_Fov;                    // +0x3c  pub::Player::SetCamera fov
    float m_Aspect;                 // +0x40  pub::Player::SetCamera aspect
};

// 0x51 FLPACKET_SERVER_USE_ITEM. RC 06b4cda0 / ctor 06b4cde0, RS 06be79a0 / 06be79e0;
// the ctor zeroes all three fields. The argument is PayloadServerUseItem
// (rpc_iclient_args.h). Wire: dword, word, word.
class CServerUseItemPacket : public CDAPacket {
public:
    CServerUseItemPacket() : CDAPacket(FLPACKET_SERVER_USE_ITEM), m_ObjectID(0), m_EquipID(0), m_Count(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerUseItemPacket>(outPacket);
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
        return RPCWirePacketFactory<CServerFormationUpdatePacket>(outPacket);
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
        return RPCWirePacketFactory<CServerObjectCargoUpdatePacket>(outPacket);
    }
    unsigned int m_ObjectID;        // +0x20  SendServerObjectCargoUpdate objectID
    unsigned int m_ArchID;          // +0x24  EquipDesc::ArchId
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
        return RPCWirePacketFactory<CServerSetMusicPacket>(outPacket);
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
        return RPCWirePacketFactory<CServerLoadHintPacket>(outPacket);
    }
    unsigned char* m_Data;          // +0x20  owned, operator new / operator delete
    unsigned int m_Size;            // +0x24
    unsigned int m_Kind;            // +0x28  BaseHint::Kind
};

#include "../include/rpc_iclient_args.h" // PayloadServerSetDirective (0x4e)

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
        return RPCWirePacketFactory<CServerSetDirectivePacket>(outPacket);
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
        return RPCWirePacketFactory<CServerPlayerListPacket>(outPacket);
    }
    unsigned int m_Kind;            // +0x20  PLAYER_LIST_KIND_* (rpc_iclient_args.h): 0 clear
                                  //        (SendServerPlayerListClear), 1 entry
                                  //        (SendServerPlayerListAdd), 2 drop (SendServerPlayerListRemove)
    wchar_t* m_Name;                // +0x24  owned, CRT heap
    unsigned int m_PlayerID;        // +0x28
    // TODO: meaning. SendServerPlayerListAdd's alreadyPresent byte; Server passes 1 for players already present and 0
    // for the newcomer, the client tests it against zero. Raw byte here, SETNZ on receive.
    unsigned char m_AlreadyPresent;     // +0x2c
};

#include "../include/common_archetype.h" // CollisionGroupDesc (0x48)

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
        return RPCWirePacketFactory<CServerSetCollisionGroupsPacket>(outPacket);
    }
    std::list<CollisionGroupDesc> m_Groups; // +0x20
};

#include "../include/common_reputation.h" // Costume (0x4f)

// The accessory slots of a Costume; every receiver copies a costume into one of these.
constexpr unsigned int RPC_COSTUME_ACCESSORY_SLOTS =
    sizeof(::Costume::AccessoryIds) / sizeof(::Costume::AccessoryIds[0]);
// The text ids the game's comm record holds (freelancer.exe ClientSendComm, 0053c044).
constexpr int RPC_COMM_TEXT_ID_SLOTS = 16;

// 0x4f FLPACKET_SERVER_SENDCOMM. RC factory 06b4ccd0 / ctor 06b4cd10 / deleting dtor
// 06b4cd50 (body 06b4cd70), RS 06be78d0 / 06be7910 / 06be7950 (body 06be7970); RC and RS are
// identical except where Decode says so. Size 0x78, every field at its retail offset: the
// accessory loop of the sender runs past m_Body.AccessoryIds when the count exceeds 8 and lands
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
        return RPCWirePacketFactory<CServerSendCommPacket>(outPacket);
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
        return RPCWirePacketFactory<CServerMiscObjUpdatePacket>(outPacket);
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
// block +0x20..+0x9b is shared with 0x04 CREATESHIP (CRPCServerCreateObjectFields).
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
        return RPCWirePacketFactory<CServerCreateSolarPacket>(outPacket);
    }
    CRPCServerCreateObjectFields m_Object; // +0x20..+0x9b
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

// ===== SERVER 0x20..0x3f =====
// Native SERVER classes 0x20..0x3f, one class per id compiled into both remote DLLs.
// The RC and RS constructors and codecs of every class below differ only in their
// addresses; comments name the RC address first, then RS.
// Constructors write exactly the payload fields the native constructors write.

#include "../include/common_reputation.h" // Reputation::Relation (0x29, 0x2b)

struct EquipDescVector;

// --- equipment list: 0x24 SETEQUIPMENT, 0x25 SETCARGO ---

// RPCServerEquipRecord, CRPCServerEquipHandle and CServerEquipListPacketBase are
// declared once in remote_equipment_codecs.h; their bodies stay in
// remote_server_channel_codecs.cpp.
#include "remote_equipment_codecs.h"

// RC 06b38210 (__cdecl, the senders' builder): one record per EquipDesc of source;
// all false keeps only the items whose bEquipped byte is 0.
void RPCServerEquipHandleFromVector(const EquipDescVector* source,
    CRPCServerEquipHandle* handle, bool all);
// RS 06bd5130 (__cdecl, the receivers' converter): records -> EquipDesc elements.
void RPCServerEquipVectorFromHandle(const CRPCServerEquipHandle* handle,
    EquipDescVector* dest);

template<unsigned int packetTypeID>
class CServerEquipListPacket : public CServerEquipListPacketBase {
public:
    CServerEquipListPacket() : CServerEquipListPacketBase(packetTypeID) {}
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerEquipListPacket>(outPacket);
    }
};

// 0x24: RC factory 06b4a090 / ctor 06b4a0d0, RS 06be4b90 / 06be4bd0.
using CServerSetEquipmentPacket = CServerEquipListPacket<FLPACKET_SERVER_SETEQUIPMENT>;
// 0x25: RC factory 06b4a100 / ctor 06b4a140, RS 06be4c00 / 06be4c40.
using CServerSetCargoPacket = CServerEquipListPacket<FLPACKET_SERVER_SETCARGO>;

// 0x21 FLPACKET_SERVER_SYSTEM_SWITCH_OUT: RC 06b4a6b0 / ctor 06b4a6f0, RS 06be51b0 /
// 06be51f0; two dwords, ctor writes neither.
using CServerSystemSwitchOutPacket = CDwordPairPacket<FLPACKET_SERVER_SYSTEM_SWITCH_OUT>;

// 0x27 FLPACKET_SERVER_REQUESTCREATESHIPRESP: RC 06b49ff0 / ctor 06b4a030, RS
// 06be4af0 / 06be4b30; ctor writes no payload field. Wire: raw byte, dword.
class CServerRequestCreateShipRespPacket : public CDAPacket {
public:
    CServerRequestCreateShipRespPacket() : CDAPacket(FLPACKET_SERVER_REQUESTCREATESHIPRESP) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerRequestCreateShipRespPacket>(outPacket);
    }
    unsigned char m_Success; // +0x20 TODO: response byte semantics; kept raw
    unsigned int m_ShipID;  // +0x24 TODO: semantics unproven
};

// 0x2a FLPACKET_SERVER_ADJUSTATTITUDE: RC 06b4b000 / ctor 06b4b040, RS 06be5b20 /
// 06be5b60; ctor writes no payload field. Wire: dword, float (FLD/FSTP on encode,
// integer MOV on decode).
class CServerAdjustAttitudePacket : public CDAPacket {
public:
    CServerAdjustAttitudePacket() : CDAPacket(FLPACKET_SERVER_ADJUSTATTITUDE) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerAdjustAttitudePacket>(outPacket);
    }
    unsigned int m_VibeHandle; // +0x20 TODO: group/vibe id semantics unproven
    float m_Attitude;        // +0x24 TODO: attitude delta semantics unproven
};

// 0x2f FLPACKET_SERVER_SETREMOVEITEM: RC 06b49e90 / ctor 06b49ed0, RS 06be4970 /
// 06be49b0; the ctor writes +0x20 = 0, +0x24 = +0x28 = -1. Wire: three dwords.
class CServerSetRemoveItemPacket : public CDwordTriplePacket<FLPACKET_SERVER_SETREMOVEITEM> {
public:
    CServerSetRemoveItemPacket() {
        Field_0x00 = 0;
        Field_0x04 = 0xffffffffu;
        Field_0x08 = 0xffffffffu;
    }
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerSetRemoveItemPacket>(outPacket);
    }
};

// 0x30 SETCASH (RC 06b49d80 / 06b49dc0, RS 06be4840 / 06be4880), 0x3e SETNUMKILLS
// (RC 06b4c530 / 06b4c570, RS 06be7130 / 06be7170), 0x3f SETMISSIONSUCCESSES (RC
// 06b4c5d0 / 06b4c610, RS 06be71d0 / 06be7210): one dword the ctor leaves unset.
using CServerSetCashPacket = CScalarPacket<FLPACKET_SERVER_SETCASH, unsigned int, false>;
using CServerSetNumKillsPacket = CScalarPacket<FLPACKET_SERVER_SETNUMKILLS, unsigned int, false>;
using CServerSetMissionSuccessesPacket = CScalarPacket<FLPACKET_SERVER_SETMISSIONSUCCESSES, unsigned int, false>;

// 0x39 FLPACKET_SERVER_SCANNOTIFY: RC 06b4ce40 / ctor 06b4ce80, RS 06be7a40 /
// 06be7a80; two dwords, ctor writes neither.
using CServerScanNotifyPacket = CDwordPairPacket<FLPACKET_SERVER_SCANNOTIFY>;

// 0x20 GFMISSIONVENDORACCEPTANCE (RC factory 06b4c380 / ctor 06b4c3c0, E 06b3dd00,
// D 06b3de40, dtor 06b3e1b0, set helper 06b3dcc0; RS 06be6f60 / 06be6fa0) and 0x26
// GFUPDATECHAR (RC 06b4ba70 / 06b4bab0, E 06b3ce10, D 06b3cf50, dtor 06b3d0e0, set
// helper 06b3cdd0; RS 06be65b0 / 06be65f0): instruction-identical to 0x1a in both DLLs
// (address-masked compare); the ctors differ only in store order. Size 0x28.
using CServerGFMissionVendorAcceptancePacket = CServerBlobPacket<FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE>;
using CServerGFUpdateCharPacket = CServerBlobPacket<FLPACKET_SERVER_GFUPDATECHAR>;

// 0x22 FLPACKET_SERVER_SYSTEM_SWITCH_IN: RC factory 06b4a750 / ctor 06b4a790, RS
// 06be5250 / 06be5290 (size 0x44). The ctor zeroes m_Position and seeds m_Orientation
// {w=1,0,0,0}; it leaves the two dwords. Wire: dword, dword, m_Position (one 12-byte
// reservation), m_Orientation (one 16-byte reservation), all integer copies (RC
// 06b3a160 / 06b39ec0). The IClient argument is PayloadServerSystemSwitchIn.
class CServerSystemSwitchInPacket : public CDAPacket {
public:
    CServerSystemSwitchInPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerSystemSwitchInPacket>(outPacket);
    }
    unsigned int m_ShipID; // +0x20 object id (argument +0x00)
    unsigned int m_JumpObjTypeBits; // +0x24 jump object type bits (argument +0x04)
    Vector m_Position;         // +0x28
    Quaternion m_Orientation;  // +0x34
};

// 0x31 FLPACKET_SERVER_EXPLODEASTEROIDMINE: RC factory 06b4ab50 / ctor 06b4ab90, RS
// 06be5670 / 06be56b0 (size 0x30). The ctor zeroes all four dwords. Wire: dword, then
// the Vector as one 12-byte reservation (integer copy).
class CServerExplodeAsteroidMinePacket : public CDAPacket {
public:
    CServerExplodeAsteroidMinePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerExplodeAsteroidMinePacket>(outPacket);
    }
    unsigned int m_MineID; // +0x20 TODO: object id per contract; semantics unproven
    Vector m_Position;         // +0x24 TODO: explosion position; semantics unproven
};

// 0x38 FLPACKET_SERVER_ITEMTRACTORED: RC factory 06b4a4d0 / ctor 06b4a510, RS
// 06be4fd0 / 06be5010 (size 0x2c). The ctor zeroes every field. Wire: dword, dword,
// word, word. The IClient argument is PayloadServerItemTractored.
class CServerItemTractoredPacket : public CDAPacket {
public:
    CServerItemTractoredPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerItemTractoredPacket>(outPacket);
    }
    unsigned int m_LootID;   // +0x20 loot object id
    unsigned int m_ShipID;   // +0x24 tractoring ship id
    unsigned short m_TractorEquipID; // +0x28 tractor equipment id
    unsigned short m_UnitsTaken; // +0x2a units taken
};

// 0x2e FLPACKET_SERVER_SETADDITEM: RC factory 06b49e20 / ctor 06b49e60 / dtor 06b3c800,
// RS 06be48e0 / 06be4920 / 06bee710 (size 0x40). The ctor writes only m_HardpointSize =
// 0, the +0x39 byte = 0 and m_Hardpoint = null; the dtor frees a non-null m_Hardpoint.
// Wire: m_ArchID, m_ID, m_Count, m_Health (FLD/FSTP on encode, MOV on decode), raw byte
// m_Equipped, raw byte m_Mission, m_AddResult, m_HardpointSize, then m_HardpointSize bytes
// only when it is non-zero. Decode differs between the DLLs (see the .cpp).
class CServerSetAddItemPacket : public CDAPacket {
public:
    CServerSetAddItemPacket();
    ~CServerSetAddItemPacket() override;
    CServerSetAddItemPacket(const CServerSetAddItemPacket&) = delete;
    CServerSetAddItemPacket& operator=(const CServerSetAddItemPacket&) = delete;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerSetAddItemPacket>(outPacket);
    }
    // RC 06b3cd50 (thiscall, RET 8): when length > 0 and source is non-null, m_Hardpoint =
    // operator new(length + 1) with no null test, copy length + 1 bytes, m_HardpointSize =
    // length + 1. A previous block is not released.
    void SetHardpoint(const char* source, unsigned int length);
    unsigned int m_ArchID;         // +0x20 EquipDesc +0x04
    int m_Count;                   // +0x24 EquipDesc +0x14
    unsigned int m_HardpointSize;  // +0x28 strlen + 1, 0 for an internal item
    unsigned int m_AddResult;     // +0x2c IClient::SendServerSetAddItem's addResult
    unsigned int m_ID;             // +0x30 EquipDesc +0x02, zero-extended
    float m_Health;                // +0x34 EquipDesc +0x10
    unsigned char m_Equipped;     // +0x38 EquipDesc +0x0c, raw byte
    unsigned char m_Mission;      // +0x39 EquipDesc +0x18, raw byte
    char* m_Hardpoint;             // +0x3c owned, operator new(m_HardpointSize)
};

// 0x32 FLPACKET_SERVER_REQUESTSPACESCRIPT: RC factory 06b4b950 / ctor 06b4b990 / dtor
// 06b43ed0, RS 06be6470 / 06be64b0 / (own dtor via 06be64f0) (size 0x3c). Retail's ctor
// zeroes +0x20, +0x28..+0x30 and m_Name, sets m_Mode = 1 and leaves m_NameSize; the port's also
// sets m_NameSize to 0. The dtor frees a non-null m_Name. Wire: dword, m_NameSize, then m_NameSize
// bytes when it is non-zero; +0x28..+0x34 never cross the wire. Retail's RS Decode copies
// the name into m_Name WITHOUT allocating it (m_Name is null from the ctor) and faults; the
// port's Decode skips the name's bytes and keeps m_Name null.
class CServerRequestSpaceScriptPacket : public CDAPacket {
public:
    CServerRequestSpaceScriptPacket();
    ~CServerRequestSpaceScriptPacket() override;
    CServerRequestSpaceScriptPacket(const CServerRequestSpaceScriptPacket&) = delete;
    CServerRequestSpaceScriptPacket& operator=(const CServerRequestSpaceScriptPacket&) = delete;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerRequestSpaceScriptPacket>(outPacket);
    }
    // RC 06b44240 (thiscall, RET 8): when length > 0 and source is non-null, free the old
    // m_Name, m_Name = operator new(length + 1) with no null test, copy length + 1 bytes,
    // m_NameSize = length + 1.
    void SetName(const char* source, unsigned int length);
    unsigned int m_ObjectID;   // +0x20 object id (argument +0x000)
    unsigned int m_NameSize;     // +0x24 strlen + 1
    unsigned int m_Position[3];  // +0x28 argument +0x108..+0x110, float bits; not on the wire
    unsigned char m_Mode;        // +0x34 1 unless the argument's +0x114 is 2; not on the wire
    char* m_Name;                // +0x38 owned
};

// 0x33 FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE: RC factory 06b4b350 / ctor 06b4b390, RS
// 06be5e70 / 06be5eb0 (size 0x2c); the ctor writes no payload field. Wire: dword,
// dword (the sender zero-extends a byte), word. The IClient argument is
// ServerMissionObjectiveStateInfo.
class CServerSetMissionObjectiveStatePacket : public CDAPacket {
public:
    CServerSetMissionObjectiveStatePacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerSetMissionObjectiveStatePacket>(outPacket);
    }
    unsigned int m_MissionID;   // +0x20 argument +0x00
    unsigned int m_ObjectiveIndex;   // +0x24 argument byte +0x04, zero-extended
    unsigned short m_State; // +0x28 argument word +0x08
};

// 0x34 FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE: RC factory 06b4b530 / ctor 06b4b570 / dtor
// 06b4b5c0, RS 06be6050 / 06be6090 / 06be60e0 (size 0x30). The ctor zeroes m_TextSize and
// m_TextData only; the dtor frees a non-null m_TextData. Wire: dword, dword (the sender
// zero-extends a byte), m_TextSize, m_TextSize bytes of a flattened FmtStr. The IClient
// argument is ServerReplaceMissionObjectiveInfo.
class CServerReplaceMissionObjectivePacket : public CDAPacket {
public:
    CServerReplaceMissionObjectivePacket()
        : CDAPacket(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE), m_TextSize(0), m_TextData(nullptr) {}
    ~CServerReplaceMissionObjectivePacket() override;
    CServerReplaceMissionObjectivePacket(const CServerReplaceMissionObjectivePacket&) = delete;
    CServerReplaceMissionObjectivePacket& operator=(
        const CServerReplaceMissionObjectivePacket&) = delete;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerReplaceMissionObjectivePacket>(outPacket);
    }
    unsigned int m_MissionID;  // +0x20 mission id (argument +0x00)
    unsigned int m_ObjectiveIndex;       // +0x24 argument byte +0x20, zero-extended
    unsigned int m_TextSize;    // +0x28
    unsigned char* m_TextData;  // +0x2c owned, flattened argument +0x04 FmtStr
};

// The {m_Size, m_Data} member block (a flattened FmtStr) of 0x35 SETMISSIONOBJECTIVES (+0x28,
// +0x30) and 0x29 SETREPUTATION (+0x20, +0x28). The packet ctors zero both dwords inline
// (RS 06be641f..06be6428 / 06be5a90..06be5a99), each block an EH state of its own. The
// destructor RS 06bdabb0 / RC 06b3ede0 frees a non-null m_Data; the packet dtors run it
// inline for B then A after their list (RS 06bdab6a..06bdab8b / 06bdd579..06bdd598), and
// the unwind funclets of both ctors and both dtors call it (RS 06c0a428/433, 06c0a4b8/4c3,
// 06c0a728/733, 06c0a778/783; RC calls at 06b6a79e/7a9, 06b6a95e/969, 06b6aa4e/a59,
// 06b6aa9e/aa9).
struct CRPCServerFlatTextBlock {
    CRPCServerFlatTextBlock() : m_Size(0), m_Data(nullptr) {}
    ~CRPCServerFlatTextBlock() {
        if (m_Data != nullptr) ::operator delete(m_Data);
    }
    CRPCServerFlatTextBlock(const CRPCServerFlatTextBlock&) = delete;
    CRPCServerFlatTextBlock& operator=(const CRPCServerFlatTextBlock&) = delete;
    unsigned int m_Size;   // +0x00
    unsigned char* m_Data; // +0x04 owned
};

// One objective of 0x35: operator new(0xc) in the sender (06b36c00) and the decoder
// (06b452f0); state is not initialised by either before it is written.
struct RPCServerMissionObjectiveRecord {
    unsigned char state;  // +0x00 entry +0x18, low byte
    unsigned int size;    // +0x04 flattened FmtStr size
    unsigned char* data;  // +0x08 owned, flattened entry FmtStr
};

// 0x35 FLPACKET_SERVER_SETMISSIONOBJECTIVES: RC factory 06b4b880 / ctor 06b4b8c0 / dtor
// 06b44d20, RS 06be63a0 / 06be63e0 / 06bdaad0 (retail size 0x48). The ctor zeroes the two
// blocks and m_Count and builds the record list; the dtor frees every record's data and
// the record, then the members go: the list, m_TextB, m_TextA (block RAII). Wire: m_MissionID, m_Count,
// m_MissionType, m_TextA block, m_TextB block, then, only when m_Count is non-zero, every list
// record as byte state, dword size, size bytes. Retail keeps a VC6 std::list<record*> inline (+0x3c
// allocator byte, +0x40 head, +0x44 size); the port keeps this toolchain's std::list of
// the same record pointers, so sizeof differs from retail (not a cross-module type).
class CServerSetMissionObjectivesPacket : public CDAPacket {
public:
    CServerSetMissionObjectivesPacket();
    ~CServerSetMissionObjectivesPacket() override;
    CServerSetMissionObjectivesPacket(const CServerSetMissionObjectivesPacket&) = delete;
    CServerSetMissionObjectivesPacket& operator=(
        const CServerSetMissionObjectivesPacket&) = delete;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerSetMissionObjectivesPacket>(outPacket);
    }
    // RC 06b44e20 (thiscall, RET 4): a null record is ignored; otherwise append it and
    // increment m_Count.
    void PushObjective(RPCServerMissionObjectiveRecord* record);
    // RS 06bdac30 (thiscall, RET 4): the index-th record, or null past the end.
    RPCServerMissionObjectiveRecord* ObjectiveAt(unsigned int index) const;
    unsigned int m_MissionID;  // +0x20 mission id (argument +0x00)
    unsigned int m_MissionType;       // +0x24 argument byte +0x3c, zero-extended
    CRPCServerFlatTextBlock m_TextA; // +0x28 flattened argument +0x0c FmtStr
    CRPCServerFlatTextBlock m_TextB; // +0x30 flattened argument +0x24 FmtStr
    unsigned int m_Count;       // +0x38
    std::list<RPCServerMissionObjectiveRecord*> m_Objectives; // retail +0x3c..+0x44
};

// 0x3c FLPACKET_SERVER_REPAIROBJECT: RC factory 06b4c490 / ctor 06b4c4d0, RS 06be7090 /
// 06be70d0 (size 0x2c). The ctor zeroes the three dwords. Wire: three dwords. One of
// the few classes with its own Dump slot (RC 06b61bf0 / RS 06bf7dd0).
class CServerRepairObjectPacket : public CDAPacket {
public:
    CServerRepairObjectPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerRepairObjectPacket>(outPacket);
    }
    unsigned int m_ObjectID; // +0x20 Dump label "Object ID"
    unsigned int m_EquipID;  // +0x24 Dump label "Equip ID"; the sender zero-extends a word
    int m_Points;            // +0x28 Dump label "Points", printed signed
};

// 0x2d FLPACKET_SERVER_CREATECOUNTER: RC factory 06b4aa70 / ctor 06b4aab0, RS
// 06be5590 / 06be55d0 (size 0x68). The ctor zeroes every dword, seeds m_SubObjID with
// Common's SUBOBJ_ID_NONE and Orientation with {w=1,0,0,0}. Wire: four dwords, word,
// Orientation (one 16-byte reservation), three Vectors (one 12-byte reservation
// each), all integer copies (RC 06b39ec0 / 06b3a160). The sender's argument is
// FServerCreateProjectileInfo (server_createinfo.h); member comments name its field.
class CServerCreateCounterPacket : public CDAPacket {
public:
    CServerCreateCounterPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerCreateCounterPacket>(outPacket);
    }
    unsigned int m_ArchetypeNickname; // +0x20 info +0x04
    unsigned int m_ObjID;             // +0x24 info +0x00
    unsigned int m_OwnerPlayer;        // +0x28 info +0x44 (TODO: semantics unproven)
    unsigned int m_OwnerID;           // +0x2c info +0x08
    unsigned short m_SubObjID;        // +0x30 info +0x0c
    Quaternion m_Orientation;         // +0x34 info +0x1c
    Vector m_Position;                // +0x44 info +0x10
    Vector m_Velocity;                // +0x50 info +0x2c
    Vector m_AngularVelocity;              // +0x5c info +0x38 (TODO: semantics unproven)
};

// 0x37 FLPACKET_SERVER_CREATEGUIDED: RC factory 06b4a420 / ctor 06b4a460, RS
// 06be4f20 / 06be4f60 (size 0x58). The ctor writes only m_Position = 0 and
// m_Orientation = {w=1,0,0,0}. Wire: u16 Archetype::LargeIDToSmallID(nickname),
// m_OwnerID, u16 m_SubObjID, m_TargetID, u16 m_TargetSubObjID, m_ObjID, m_Position (12 bytes),
// then x, y, z, w each as (s8)ftol(f * 127.0). m_OwnerPlayer never crosses the wire:
// the decoder zeroes it. The argument struct is FServerCreateGuidedInfo.
class CServerCreateGuidedPacket : public CDAPacket {
public:
    CServerCreateGuidedPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerCreateGuidedPacket>(outPacket);
    }
    unsigned int m_OwnerPlayer;        // +0x20 info +0x2c, not on the wire
    unsigned int m_ArchetypeNickname; // +0x24 info +0x28
    unsigned int m_OwnerID;           // +0x28 info +0x30
    unsigned short m_SubObjID;        // +0x2c info +0x34
    unsigned int m_TargetID;          // +0x30 info +0x20
    unsigned short m_TargetSubObjID;  // +0x34 info +0x24
    unsigned int m_ObjID;             // +0x38 info +0x00
    Vector m_Position;                // +0x3c info +0x04
    Quaternion m_Orientation;         // +0x48 info +0x10
};

// --- 0x28 CREATELOOT ---

// One loot record, the value of a VC6 std::list node (operator new(0x50): next, prev,
// then these 0x48 bytes; RC 06b44b40 / 06b44bd0, RS 06bde900). The sender fills it from
// a FServerLootDesc (server_createinfo.h), the RS receiver copies it back into one.
struct RPCServerLootRecord {
    unsigned int lootID;            // +0x00 desc +0x00
    unsigned int contentsNickname;  // +0x04 desc +0x04; a small id (u16) on the wire
    float contentsHitPts;           // +0x08 desc +0x08
    unsigned short units;           // +0x0c desc +0x0c, low word
    unsigned short Pad0e;           // +0x0e
    unsigned int containerNickname; // +0x10 desc +0x10; a small id (u16) on the wire
    float hitPts;                   // +0x14 desc +0x14
    unsigned int nameOverride;      // +0x18 desc +0x18
    Vector position;                // +0x1c desc +0x1c
    Vector velocity;                // +0x28 desc +0x38
    Quaternion orientation;         // +0x34 desc +0x28, x and y swapped by the sender
    unsigned char markedBy;        // +0x44 desc +0x46
    unsigned char temporary;       // +0x45 desc +0x45
    unsigned char Pad46[2];         // +0x46
};
static_assert(sizeof(RPCServerLootRecord) == 0x48, "CREATELOOT list record 0x48");

// 0x28 FLPACKET_SERVER_CREATELOOT: RC factory 06b4ada0 / ctor 06b4ade0 / dtor 06b4ae90,
// RS 06be58c0 / 06be5900 (retail size 0x34). The ctor zeroes m_OwnerID and m_Kind and builds
// the list. Wire: m_OwnerID, byte m_Kind, byte list size, then per record lootID, u16 small
// id of contentsNickname, contentsHitPts (FLD/FSTP), u16 units, u16 small id of
// containerNickname, hitPts (FLD/FSTP), nameOverride, position, and ONLY in single player
// velocity and orientation, then the two bytes. Retail keeps a VC6 std::list inline
// (+0x28 allocator byte, +0x2c head, +0x30 size); the port keeps this toolchain's
// std::list of the same records, so sizeof differs from retail (not a cross-module type).
class CServerCreateLootPacket : public CDAPacket {
public:
    CServerCreateLootPacket() : CDAPacket(FLPACKET_SERVER_CREATELOOT), m_OwnerID(0), m_Kind(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerCreateLootPacket>(outPacket);
    }
    // RC 06b44b40 (thiscall, RET 4): append a copy of record.
    void AddLoot(const RPCServerLootRecord& record);
    unsigned int m_OwnerID; // +0x20 request +0x00
    unsigned char m_Kind;   // +0x24 request +0x04, low byte
    std::list<RPCServerLootRecord> m_Loot; // retail +0x28..+0x30
};

// --- relation lists: 0x29 SETREPUTATION, 0x2b SETGROUPFEELINGS ---

// RC 06b3f6c0 / 06b43da0, RS 06bddef0 / 06bdd430 (one body, the list offset differs):
// for every non-null relation of source, operator new(8) with no null test, Feeling then
// GroupId copied as integers, appended to dest.
void RPCServerRelationListAppendCopy(std::list< ::Reputation::Relation*>& dest,
    const std::list< ::Reputation::Relation*>& source);

// 0x29 FLPACKET_SERVER_SETREPUTATION: RC factory 06b4aef0 / ctor 06b4af30 / dtor 06b3ed00,
// RS 06be5a10 / 06be5a50 / 06bdd4e0 (retail size 0x68), own Dump (RC 06b3f7c0 / RS
// 06bddf70). The five presence masks are packet fields the ctor seeds with 1, 2, 4, 8 and
// 0x10. Encode recomputes m_Flags, then: m_Flags, m_Target, m_Affiliation when present, the
// display name (byte length, length * 2 bytes) and the two flattened FmtStr blocks when
// present, then on an MP server the m_Attitude float (FLD/FSTP), otherwise the relation
// count (byte or word) and per relation Feeling (FLD/FSTP), GroupId. The decoder reads
// the attitude when NOT in single player, the relations when in single player. Retail
// keeps a VC6 std::list inline (+0x48 allocator byte, +0x4c head, +0x50 size); the port
// keeps this toolchain's std::list of the same pointers, so sizeof differs from retail.
class CServerSetReputationPacket : public CDAPacket {
public:
    CServerSetReputationPacket();
    ~CServerSetReputationPacket() override;
    CServerSetReputationPacket(const CServerSetReputationPacket&) = delete;
    CServerSetReputationPacket& operator=(const CServerSetReputationPacket&) = delete;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerSetReputationPacket>(outPacket);
    }
    // RC 06b3f670 (thiscall, RET 8): when source is non-null and length > 0, m_DisplayName =
    // operator new((length + 1) * 4) with no null test, (length + 1) * 2 bytes copied,
    // m_DisplayNameLength = length + 1. A previous block is not released.
    void SetDisplayName(const wchar_t* source, unsigned int length);
    CRPCServerFlatTextBlock m_NameA;  // +0x20 flattened argument +0x18 FmtStr
    CRPCServerFlatTextBlock m_NameB;  // +0x28 flattened argument +0x30 FmtStr
    float m_Attitude;                 // +0x30 argument +0x04
    unsigned int m_MaskAffiliation;   // +0x34 ctor 1
    unsigned int m_MaskNames;         // +0x38 ctor 2
    unsigned int m_MaskDisplayName;   // +0x3c ctor 4
    unsigned int m_MaskRelationsByte; // +0x40 ctor 8
    unsigned int m_MaskRelationsWord; // +0x44 ctor 0x10
    std::list< ::Reputation::Relation*> m_Relations; // retail +0x48..+0x50, owned values
    unsigned char m_Flags;            // +0x54
    unsigned int m_Target;            // +0x58 argument +0x00, Dump label "Target"
    unsigned int m_Affiliation;       // +0x5c argument +0x08, Dump label "Affiliation"; ctor -1
    int m_DisplayNameLength;          // +0x60 wide characters, terminator included
    wchar_t* m_DisplayName;           // +0x64 owned
};

// 0x2b FLPACKET_SERVER_SETGROUPFEELINGS: RC factory 06b49f20 / ctor 06b49f60 / dtor
// 06b43870, RS 06be4a00 / 06be4a40 / (06bdcf40) (retail size 0x34). The ctor zeroes m_Name
// and m_NameSize and builds the list. Wire (encoder): m_NameSize, m_NameSize bytes when it is
// non-zero, then, when the low word of the list size is non-zero, per non-null relation
// Feeling (FLD/FSTP), GroupId. The encoder never writes a count, but the decoder reads a
// u16 count after the name: retail's two sides disagree, reproduced on purpose. Retail
// keeps a VC6 std::list inline (+0x28 allocator byte, +0x2c head, +0x30 size).
class CServerSetGroupFeelingsPacket : public CDAPacket {
public:
    CServerSetGroupFeelingsPacket() : CDAPacket(FLPACKET_SERVER_SETGROUPFEELINGS), m_Name(nullptr), m_NameSize(0) {}
    ~CServerSetGroupFeelingsPacket() override;
    CServerSetGroupFeelingsPacket(const CServerSetGroupFeelingsPacket&) = delete;
    CServerSetGroupFeelingsPacket& operator=(const CServerSetGroupFeelingsPacket&) = delete;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerSetGroupFeelingsPacket>(outPacket);
    }
    // RC 06b43920 (thiscall, RET 8): free the old m_Name, m_Name = operator new(size) with no
    // null test, strncpy(m_Name, source, size), m_NameSize = size.
    void SetName(const char* source, unsigned int size);
    char* m_Name;              // +0x20 owned
    unsigned int m_NameSize;   // +0x24 strlen + 1
    std::list< ::Reputation::Relation*> m_Relations; // retail +0x28..+0x30, owned values
};

// 0x2c FLPACKET_SERVER_CREATEMINE: RC factory 06b4a9a0 / ctor 06b4a9e0, RS 06be54c0 /
// 06be5500 (size 0x68). The ctor zeroes every field and seeds m_Orientation {w=1,0,0,0};
// unlike 0x2d it leaves m_SubObjID 0. Wire: m_ObjID, u16 small id of m_ArchetypeNickname,
// m_OwnerID, u16 m_SubObjID, m_Position, and ONLY in single player m_Orientation, m_Velocity,
// m_AngularVelocity, all integer copies (RC 06b3a160 / 06b39ec0). m_OwnerPlayer never crosses the
// wire; the decoder zeroes it. The argument is FServerCreateProjectileInfo.
class CServerCreateMinePacket : public CDAPacket {
public:
    CServerCreateMinePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerCreateMinePacket>(outPacket);
    }
    unsigned int m_ObjID;             // +0x20 info +0x00
    unsigned int m_ArchetypeNickname; // +0x24 info +0x04
    unsigned int m_OwnerID;           // +0x28 info +0x08
    unsigned short m_SubObjID;        // +0x2c info +0x0c
    Quaternion m_Orientation;         // +0x30 info +0x1c
    Vector m_Position;                // +0x40 info +0x10
    Vector m_Velocity;                // +0x4c info +0x2c
    Vector m_AngularVelocity;              // +0x58 info +0x38 (TODO: semantics unproven)
    unsigned int m_OwnerPlayer;        // +0x64 info +0x44, not on the wire
};

// 0x3d FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE: RC factory 06b4cf60 / ctor 06b4cfa0 /
// dtor 06b45490 (sets its vtable, then the equipment base dtor 06b4f860), RS 06be7b80 /
// 06be7bc0 / 06bda7c0 (size 0x2c). The ctor zeroes the handle, m_Flag and m_ObjectID. Wire:
// m_ObjectID, raw byte m_Flag, then the equipment list (06b4f8d0 / 06b4fb10).
class CServerRemoteObjectCargoUpdatePacket : public CServerEquipListPacketBase {
public:
    CServerRemoteObjectCargoUpdatePacket()
        : CServerEquipListPacketBase(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE), m_Flag(0), m_ObjectID(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerRemoteObjectCargoUpdatePacket>(outPacket);
    }
    unsigned char m_Flag;    // +0x24 IClient::SendServerRemoteObjectCargoUpdate flag, raw byte
    unsigned int m_ObjectID; // +0x28 IClient::SendServerRemoteObjectCargoUpdate objectID
};

// ===== end SERVER 0x20..0x3f =====

// ===== SERVER 0x01..0x1f part 2 =====
// 0x03 CHARACTERINFO sits here because its wire record holds an CRPCServerEquipHandle by
// value.
#include "../include/common_archetype.h" // CollisionGroupDesc

// The id block a wire record points to: operator new(0x18), four dwords, a count and
// an operator new(count * 4) array. Built from a Costume by the sender (RC 06b355f8 /
// 06b3569a), read back into one by HandleCharacterInfo (RS 06bd49f4..06bd4af7).
struct RPCServerCostumeBlock {
    unsigned int head; // +0x00 Costume::PartIds[0]
    unsigned int body; // +0x04 Costume::PartIds[1]
    unsigned int leftHand; // +0x08 Costume::PartIds[2]
    unsigned int rightHand; // +0x0c Costume::PartIds[3]
    int count;               // +0x10 Costume::AccessoryCount
    unsigned int* ids;       // +0x14 Costume::AccessoryIds, count entries
};

// RS 06bd4ed0 (scalar deleting dtor, = rpclocal 06d84c10) and the packet dtor's
// inline pair in RS 06bdea60: a non-null ids array is freed, then the block.
void RPCServerCostumeBlockFree(RPCServerCostumeBlock* block);

// The wire record, operator new(0x27c) in retail (RC sender 06b353df, decoder RS
// 06bdec90, receiver copy RS 06bdfbc0). Member order is the record's. The two strings
// are retail MSVCP60 basic_string<unsigned short>; here std::wstring (no retail ABI).
struct CRPCServerCharacterRecord {
    // The decoder's / copy's inline ctor (RS 06bdecb3..06bded56): name byte, both flag
    // bytes, the strings, +0x224, +0x228, +0x22c, +0x244..+0x25c, +0x260, the handle,
    // the collision list and both block pointers. +0x230..+0x240 are left alone in
    // retail and zeroed here; every path overwrites them before they are read.
    CRPCServerCharacterRecord();
    // The member teardown every owner runs (packet dtor RS 06bdea60 pass 1, receiver
    // RS 06bd4cbe..06bd4d33): m_ComCostume, m_BaseCostume, then the members in reverse order: the
    // collision list, the equipment handle (RS 06bdc790), m_Description, m_CharacterName.
    ~CRPCServerCharacterRecord();
    CRPCServerCharacterRecord(const CRPCServerCharacterRecord&) = delete;
    CRPCServerCharacterRecord& operator=(const CRPCServerCharacterRecord&) = delete;

    CHARACTER_ID m_Name;               // +0x000
    unsigned char m_IsRestart;       // +0x200 CharacterInfo::bIsRestart, raw on the wire
    unsigned char m_IsAutoSave;       // +0x201 CharacterInfo::bIsAutoSave, raw on the wire
    std::wstring m_CharacterName;              // +0x204 CharacterInfo::Name
    std::wstring m_Description;              // +0x214 CharacterInfo::Description
    unsigned int m_DescripStrID;        // +0x224 <- CharacterInfo +0x224 DescripStrId
    unsigned int m_TimestampLow;        // +0x228 <- +0x228 TimestampLow
    unsigned int m_TimestampHigh;        // +0x22c <- +0x22c TimestampHigh
    unsigned int m_ShipArchetype;        // +0x230 <- +0x230 ShipArchetype
    unsigned int m_Money;        // +0x234 <- +0x234 Money
    unsigned int m_SystemID;        // +0x238 <- +0x260 SystemId
    unsigned int m_BaseID;        // +0x23c <- +0x264 BaseId
    unsigned int m_LocationID;        // +0x240 <- +0x268 LocationId
    unsigned int m_VoiceID;        // +0x244 <- +0x26c VoiceId
    unsigned int m_Rank;        // +0x248 <- +0x270 Rank
    unsigned int Field_0x24c;        // +0x24c zeroed by the record ctors, never filled by the sender nor read by the
                                     // receiver; the codecs carry it
    unsigned int m_HullStatusBits;        // +0x250 <- +0x244 HullStatus bits (encoder FLD/FSTP)
    unsigned int m_NumKills;        // +0x254 <- +0x238 NumKills
    unsigned int m_NumMissionFailures;        // +0x258 <- +0x240 NumMissionFailures
    unsigned int m_NumMissionSuccesses;        // +0x25c <- +0x23c NumMissionSuccesses
    unsigned char m_EquipmentCount;       // +0x260 equipment element count (low byte of size)
    CRPCServerEquipHandle m_Equipment; // +0x264 the 4-byte handle, inline
    std::list<CollisionGroupDesc> m_CollisionGroups; // +0x268 Common.dll's list
    RPCServerCostumeBlock* m_ComCostume; // +0x274 <- CharacterInfo::ComCostume
    RPCServerCostumeBlock* m_BaseCostume; // +0x278 <- CharacterInfo::BaseCostume
};

// 0x03 FLPACKET_SERVER_CHARACTERINFO (CDAPCharacterInfo). RC factory 06b4b1e0 / ctor
// 06b4b220 / dtor 06b42c70, RS 06be5d00 / 06be5d40 / 06be1280 (body 06bdea60);
// operator new(0x30). The ctor builds only the record list (+0x24 allocator byte,
// +0x28 dummy, +0x2c size 0); +0x20 is left unset. Codecs RC 06b41aa0 / 06b40500,
// RS 06be00e0 / 06bdebe0 (encoders and RS decoder instruction-identical to rpclocal
// 06d949d0 / 06d934d0; the RC decoder bounds the name and checks byte runs before it
// allocates them). Dump RC 06b40340 / RS 06bdea20.
class CDAPCharacterInfo : public CDAPacket {
public:
    CDAPCharacterInfo() : CDAPacket(FLPACKET_SERVER_CHARACTERINFO) {}
    // RS 06bdea60: pass 1 deletes every non-null record, pass 2 frees the nodes.
    ~CDAPCharacterInfo() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CDAPCharacterInfo>(outPacket);
    }
    unsigned int m_SaveFailureCount;                   // +0x20 CCharacterSet +0x14
    std::list<CRPCServerCharacterRecord*> m_Records;   // +0x24 retail VC6 list<record*>
};

// ===== end SERVER 0x01..0x1f part 2 =====
