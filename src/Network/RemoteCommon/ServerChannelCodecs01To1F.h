// The server packet classes of ids 0x01..0x1f, with CHARACTERINFO's wire records (defined in
// ServerChannelCodecs01To1F.cpp).
//
// Not standalone: included at the end of ServerChannelCodecs.h, whose includes and
// declarations it relies on.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#pragma once

#include "ServerChannelCodecs.h"
#include "Server/CharacterSet.h" // CharacterSet::CharacterInfo (CHARACTERINFO)

// 0x01 FLPACKET_SERVER_CONNECTRESPONSE and 0x02 FLPACKET_SERVER_LOGINRESPONSE: one scalar each,
// the types OnConnect and CClientImpl::SendServerLoginResponse take.
class CConnectResponsePacket : public CScalarPacket<FLPACKET_SERVER_CONNECTRESPONSE, unsigned int> {
public:
    void Dump(std::ostream& out) const override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CConnectResponsePacket>(outPacket);
    }
};
class CLoginResponsePacket : public CScalarPacket<FLPACKET_SERVER_LOGINRESPONSE, unsigned char> {
public:
    void Dump(std::ostream& out) const override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CLoginResponsePacket>(outPacket);
    }
};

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
// Wire: dword m_ObjectID, byte m_Destroyed, dword Cause, dword InflictorId, word entry
// count, then per entry word SubObjId, byte Fate, float HitPts. m_InflictorOwner
// (+0x3c) never travels.
class CDAPDamageSpaceObj : public CDAPacket {
public:
    CDAPDamageSpaceObj() : CDAPacket(FLPACKET_SERVER_DAMAGEOBJECT) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CDAPDamageSpaceObj>(outPacket);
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
        return RPCPacketFactory<CServerDestroyObjectPacket>(outPacket);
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
        return RPCPacketFactory<CServerLaunchPacket>(outPacket);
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
        return RPCPacketFactory<CServerCharSelectVerifiedPacket>(outPacket);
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
        return RPCPacketFactory<CServerActivateObjectPacket>(outPacket);
    }
    unsigned int m_ObjectID;
    unsigned char m_Activate; // Raw native byte, never normalized.
    unsigned int m_ActivateParam; // Activate-state index (IClientArgs.h).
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
        return RPCPacketFactory<CServerCreateShipPacket>(outPacket);
    }
    RPCServerCreateObjectFields m_Object; // +0x20..+0x9b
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

    // FUN_06b3f970. Defined in ClientImplServerChannel.cpp.
    void SetDisplayName(const wchar_t* name);
};

// ===== end SERVER 0x01..0x1f =====

// ===== SERVER 0x01..0x1f part 2 =====

// The id block a wire record points to: operator new(0x18), four dwords, a count and
// an operator new(count * 4) array. Built from a Costume by the sender (RC 06b355f8 /
// 06b3569a), read back into one by HandleCharacterInfo (RS 06bd49f4..06bd4af7).
struct RPCServerCostumeBlock {
    unsigned int head; // +0x00 Costume::m_PartIDs[0]
    unsigned int body; // +0x04 Costume::m_PartIDs[1]
    unsigned int leftHand; // +0x08 Costume::m_PartIDs[2]
    unsigned int rightHand; // +0x0c Costume::m_PartIDs[3]
    int count;               // +0x10 Costume::AccessoryCount
    unsigned int* ids;       // +0x14 Costume::m_AccessoryIDs, count entries

    // The sender's block from an inline Costume (RC 06b355f8).
    static RPCServerCostumeBlock* FromCostume(const Costume& source);
    // The receiver's deep copy of source into *out (RS 06bdfdae); a null source leaves *out.
    static void Copy(RPCServerCostumeBlock** out, const RPCServerCostumeBlock* source);
};

// RS 06bd4ed0 (scalar deleting dtor, = rpclocal 06d84c10) and the packet dtor's
// inline pair in RS 06bdea60: a non-null ids array is freed, then the block.
void RPCServerCostumeBlockFree(RPCServerCostumeBlock* block);

// The wire record, operator new(0x27c) in retail (RC sender 06b353df, decoder RS
// 06bdec90, receiver copy RS 06bdfbc0). Member order is the record's. The two strings
// are retail MSVCP60 basic_string<unsigned short>; here std::wstring (no retail ABI).
struct RPCServerCharacterRecord {
    // The decoder's / copy's inline ctor (RS 06bdecb3..06bded56): name byte, both flag
    // bytes, the strings, +0x224, +0x228, +0x22c, +0x244..+0x25c, +0x260, the handle,
    // the collision list and both block pointers. +0x230..+0x240 are left alone in
    // retail and zeroed here; every path overwrites them before they are read.
    RPCServerCharacterRecord();
    // The member teardown every owner runs (packet dtor RS 06bdea60 pass 1, receiver
    // RS 06bd4cbe..06bd4d33): comCostume, baseCostume, then the members in reverse order: the
    // collision list, the equipment handle (RS 06bdc790), m_Description, characterName.
    ~RPCServerCharacterRecord();
    RPCServerCharacterRecord(const RPCServerCharacterRecord&) = delete;
    RPCServerCharacterRecord& operator=(const RPCServerCharacterRecord&) = delete;
    // The sender's fill from one CharacterInfo (RC 06b353cf).
    void FillFromInfo(const CharacterSet::CharacterInfo* source);
    // The receiver's fill of one CharacterInfo (HandleCharacterInfo, RS 06bd48e7).
    void FillInfo(CharacterSet::CharacterInfo* dest) const;

    CharacterID name;               // +0x000
    unsigned char isRestart;       // +0x200 CharacterInfo::isRestart, raw on the wire
    unsigned char isAutoSave;       // +0x201 CharacterInfo::isAutoSave, raw on the wire
    std::wstring characterName;              // +0x204 CharacterInfo::Name
    std::wstring description;              // +0x214 CharacterInfo::Description
    unsigned int descripStrID;        // +0x224 <- CharacterInfo +0x224 descripStrID
    unsigned int timestampLow;        // +0x228 <- +0x228 timestampLow
    unsigned int timestampHigh;        // +0x22c <- +0x22c timestampHigh
    unsigned int shipArchetype;        // +0x230 <- +0x230 ShipArchetype
    unsigned int money;        // +0x234 <- +0x234 Money
    unsigned int systemID;        // +0x238 <- +0x260 SystemId
    unsigned int baseID;        // +0x23c <- +0x264 BaseId
    unsigned int locationID;        // +0x240 <- +0x268 LocationId
    unsigned int voiceID;        // +0x244 <- +0x26c VoiceId
    unsigned int rank;        // +0x248 <- +0x270 Rank
    unsigned int Field_0x24c;        // +0x24c zeroed by the record ctors, never filled by the sender nor read by the
                                     // receiver; the codecs carry it
    unsigned int hullStatusBits;        // +0x250 <- +0x244 hullStatus bits (encoder FLD/FSTP)
    unsigned int numKills;        // +0x254 <- +0x238 numKills
    unsigned int numMissionFailures;        // +0x258 <- +0x240 numMissionFailures
    unsigned int numMissionSuccesses;        // +0x25c <- +0x23c numMissionSuccesses
    unsigned char equipmentCount;       // +0x260 equipment element count (low byte of size)
    RPCServerEquipHandle equipment; // +0x264 the 4-byte handle, inline
    std::list<CollisionGroupDesc> collisionGroups; // +0x268 Common.dll's list
    RPCServerCostumeBlock* comCostume; // +0x274 <- CharacterInfo::comCostume
    RPCServerCostumeBlock* baseCostume; // +0x278 <- CharacterInfo::BaseCostume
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
    // Appends a deep copy of every non-null record to dest (RS 06bdfb70).
    void CopyRecordsTo(std::list<RPCServerCharacterRecord*>& dest) const;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CDAPCharacterInfo>(outPacket);
    }
    unsigned int m_SaveFailureCount;                   // +0x20 CharacterSet +0x14
    std::list<RPCServerCharacterRecord*> m_Records;   // +0x24 retail VC6 list<record*>
};

// ===== end SERVER 0x01..0x1f part 2 =====
