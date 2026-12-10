// The server packet classes of ids 0x01..0x1f, with CHARACTERINFO's wire records (defined in
// ServerChannelCodecs01To1F.cpp).
//
// Not standalone: included at the end of ServerChannelCodecs.h, whose includes and
// declarations it relies on.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#pragma once

#include "ServerChannelCodecs.h"
#include "Server/CharacterSet.h"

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
// SERVER classes shared by both remote DLLs, with the same bodies in both. Field names are
// payload-relative where the meaning is not known. Constructors initialize exactly what
// the original constructors write.

// 0x05 FLPACKET_SERVER_DAMAGEOBJECT. The constructor leaves ObjectID unset and builds Common's
// DamageList in place (DamageList()); the destructor tears that list down (~DamageList()). The
// codecs are the same as rpclocal's. Wire: dword ObjectID, byte destroyed flag, dword cause,
// dword inflictor id, word entry count, then per entry word SubObjID, byte Fate, float HitPts.
// The inflictor's owner never travels.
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
    // The sender's copy into Damage and the receiver's copy out of it are both
    // DamageList::operator= (list overwrite/insert/erase, then the byte and three dwords of
    // the tail).
    unsigned int ObjectID; // IClient::SendServerDamageObject's objectID
    DamageList Damage;
};

// 0x06 FLPACKET_SERVER_DESTROYOBJECT. The constructor zeroes the two fields. Wire: dword, byte.
class CServerDestroyObjectPacket : public CDAPacket {
public:
    CServerDestroyObjectPacket() : CDAPacket(FLPACKET_SERVER_DESTROYOBJECT), ObjectID(0), DestroyType(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerDestroyObjectPacket>(outPacket);
    }
    unsigned int ObjectID;
    // A DestroyType value (DESTROY_VANISH, DESTROY_FUSE, DESTROY_TRACTORED), sent as a byte:
    // the kind CObserver::OnObjectDestroyed gets.
    unsigned char DestroyType;
};

// 0x07 FLPACKET_SERVER_LAUNCH. The constructor leaves the three leading dwords unset, zeroes
// the position and seeds the identity quaternion {w=1,0,0,0}. Wire: three dwords, position (one 12-byte
// reservation), orientation (one 16-byte reservation), all integer copies.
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
    unsigned int ShipID;
    unsigned int LaunchObjID;
    unsigned int LaunchPosIndex;
    Vector Position;
    Quaternion Orientation;
};

// 0x08 FLPACKET_SERVER_CHARSELECTVERIFIED. The constructor writes no payload field. Wire:
// dword, then the double, moved through the x87 stack on encode and as two integer dwords on
// decode.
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
    unsigned int RepInstance; // Dump label "RepInstance"
    double Time;              // Dump label "time"
};

// 0x0a FLPACKET_SERVER_ACTIVATEOBJECT. The constructor writes no payload field. Wire: dword,
// raw byte, dword (9 bytes).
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
    unsigned int ObjectID;
    unsigned char Activate; // Raw native byte, never normalized.
    unsigned int ActivateParam; // Activate-state index (IClientArgs.h).
};

// 0x0b FLPACKET_SERVER_LAND: three dwords, the constructor writes none of them.
using CServerLandPacket = CDwordTriplePacket<FLPACKET_SERVER_LAND>;
// 0x0d FLPACKET_SERVER_SETSTARTROOM: two dwords, the constructor writes neither.
using CServerSetStartRoomPacket = CDwordPairPacket<FLPACKET_SERVER_SETSTARTROOM>;

// Single-dword lists: the constructor writes no payload field; the wire is one dword.
using CServerGFCompleteNewsBroadcastListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST, unsigned int, false>;
using CServerGFCompleteCharListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETECHARLIST, unsigned int, false>;
using CServerGFCompleteMissionComputerListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST, unsigned int, false>;
using CServerGFCompleteScriptBehaviorListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST, unsigned int, false>;
using CServerGFCompleteAmbientScriptListPacket = CScalarPacket<FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST, unsigned int, false>;

// Dword pairs: the constructor writes no payload field; the wire is two dwords.
using CServerGFDestroyNewsBroadcastPacket = CDwordPairPacket<FLPACKET_SERVER_GFDESTROYNEWSBROADCAST>;
using CServerGFDestroyCharacterPacket = CDwordPairPacket<FLPACKET_SERVER_GFDESTROYCHARACTER>;
using CServerGFDestroyMissionComputerPacket = CDwordPairPacket<FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER>;
using CServerGFDestroyScriptBehaviorPacket = CDwordPairPacket<FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR>;
using CServerGFDestroyAmbientScriptPacket = CDwordPairPacket<FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT>;

// Owned byte blocks (CServerBlobPacket).
using CServerGFScriptBehaviorPacket = CServerBlobPacket<FLPACKET_SERVER_GFSCRIPTBEHAVIOR>;
using CServerGFUpdateMissionComputerPacket = CServerBlobPacket<FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER>;
using CServerGFUpdateNewsBroadcastPacket = CServerBlobPacket<FLPACKET_SERVER_GFUPDATENEWSBROADCAST>;
using CServerGFUpdateAmbientScriptPacket = CServerBlobPacket<FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT, true>;
static_assert(sizeof(CServerGFScriptBehaviorPacket) == 0x28, "SERVER 0x1a size 0x28");
static_assert(sizeof(CServerGFUpdateAmbientScriptPacket) == 0x28, "SERVER 0x1f size 0x28");

// 0x04 FLPACKET_SERVER_CREATESHIP: the create-object block followed by CShipCreateInfo's own
// tail. The bodies are the same in both DLLs, except that RemoteClient's decoder checks the
// display-name run before it allocates it and returns PACKET_NO_MEMORY when that fails. Dump
// is the base no-op.
class CServerCreateShipPacket : public CDAPacket {
public:
    // The block, then every tail field zeroed.
    CServerCreateShipPacket();
    // DisplayName (then cleared), NameB and NameA freed when non-null, then the block's
    // members.
    ~CServerCreateShipPacket() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerCreateShipPacket>(outPacket);
    }
    RPCServerCreateObjectFields Object;
    unsigned char UsingTradelane;       // <- CShipCreateInfo::UsingTradelane
    Vector Velocity;                     // <- Velocity
    Vector AngularVelocity;              // <- AngularVelocity; never on the wire
    float Throttle;                      // <- Throttle, 127-scale byte
    unsigned int OwnerPlayer;            // <- OwnerPlayer; the low byte travels
    unsigned short GroupNameID;           // <- GroupNameID, low word
    unsigned char ReputationRank;        // <- ReputationRank, low byte
    unsigned short GroupID;           // <- GroupID, low word
    unsigned int NameASize;              // flattened FmtStr (Vibe::GetName name 1)
    unsigned char* NameA;
    unsigned int NameBSize;              // flattened FmtStr (name 2)
    unsigned char* NameB;
    int DisplayNameLength;               // wide characters, without the terminator
    wchar_t* DisplayName;                // operator new(2 * length + 2)
    unsigned int Affiliation;            // Vibe::GetAffiliation
    float Attitude;                      // Vibe::AttitudeTowards, 127-scale byte
    unsigned char MarkedBy;             // <- MarkedBy

    // Defined in ClientImplServerChannel.cpp.
    void SetDisplayName(const wchar_t* name);
};

// ===== end SERVER 0x01..0x1f =====

// ===== SERVER 0x01..0x1f part 2 =====

// The id block a wire record points to: operator new(0x18), four dwords, a count and
// an operator new(count * 4) array. Built from a Costume by the sender, read back into one by
// HandleCharacterInfo.
struct RPCServerCostumeBlock {
    unsigned int Head; // Costume::PartIDs[0]
    unsigned int Body; // Costume::PartIDs[1]
    unsigned int LeftHand; // Costume::PartIDs[2]
    unsigned int RightHand; // Costume::PartIDs[3]
    int Count;               // Costume::AccessoryCount
    unsigned int* IDs;       // Costume::AccessoryIDs, count entries

    // The sender's block from an inline Costume.
    static RPCServerCostumeBlock* FromCostume(const Costume& source);
    // The receiver's deep copy of source into *out; a null source leaves *out.
    static void Copy(RPCServerCostumeBlock** out, const RPCServerCostumeBlock* source);
};

// A non-null ids array is freed, then the block. The packet destructor does the same inline.
void RPCServerCostumeBlockFree(RPCServerCostumeBlock* block);

// The wire record, operator new(0x27c) in the original. Member order is the record's. The two
// strings are MSVCP60 basic_string<unsigned short> in the original; here std::wstring.
struct RPCServerCharacterRecord {
    // The constructor of the decoder and of the receiver's copy: the name byte, both flag
    // bytes, the strings, DescripStrID, the timestamp, VoiceID through EquipmentCount, the
    // handle, the collision list and both block pointers. ShipArchetype through LocationID
    // are left unset in the original and zeroed here; every path overwrites them before they
    // are read.
    RPCServerCharacterRecord();
    // The member teardown every owner runs (the packet destructor's first pass, the
    // receiver): ComCostume, BaseCostume, then the members in reverse order: the collision
    // list, the equipment handle, Description, CharacterName.
    ~RPCServerCharacterRecord();
    RPCServerCharacterRecord(const RPCServerCharacterRecord&) = delete;
    RPCServerCharacterRecord& operator=(const RPCServerCharacterRecord&) = delete;
    // The sender's fill from one CharacterInfo.
    void FillFromInfo(const CharacterSet::CharacterInfo* source);
    // The receiver's fill of one CharacterInfo (HandleCharacterInfo).
    void FillInfo(CharacterSet::CharacterInfo* dest) const;

    CharacterID Name;
    unsigned char IsRestart;       // CharacterInfo::IsRestart, raw on the wire
    unsigned char IsAutoSave;       // CharacterInfo::IsAutoSave, raw on the wire
    std::wstring CharacterName;              // CharacterInfo::Name
    std::wstring Description;              // CharacterInfo::Description
    unsigned int DescripStrID;        // <- CharacterInfo::DescripStrID
    unsigned int TimestampLow;        // <- TimestampLow
    unsigned int TimestampHigh;        // <- TimestampHigh
    unsigned int ShipArchetype;        // <- ShipArchetype
    unsigned int Money;        // <- Money
    unsigned int SystemID;        // <- SystemID
    unsigned int BaseID;        // <- BaseID
    unsigned int LocationID;        // <- LocationID
    unsigned int VoiceID;        // <- VoiceID
    unsigned int Rank;        // <- Rank
    // Zeroed by the record constructors, never filled by the sender nor read by the receiver;
    // the codecs carry it.
    unsigned int Field_0x24c;
    unsigned int HullStatusBits;        // <- HullStatus's bits (x87 on encode)
    unsigned int NumKills;        // <- NumKills
    unsigned int NumMissionFailures;        // <- NumMissionFailures
    unsigned int NumMissionSuccesses;        // <- NumMissionSuccesses
    unsigned char EquipmentCount;       // equipment element count (low byte of size)
    RPCServerEquipHandle Equipment; // the 4-byte handle, inline
    std::list<CollisionGroupDesc> CollisionGroups; // Common.dll's list
    RPCServerCostumeBlock* ComCostume; // <- CharacterInfo::ComCostume
    RPCServerCostumeBlock* BaseCostume; // <- CharacterInfo::BaseCostume
};

// 0x03 FLPACKET_SERVER_CHARACTERINFO (CDAPCharacterInfo). The constructor builds only the
// record list; SaveFailureCount is left unset. The encoders and RemoteServer's decoder are the
// same as rpclocal's; RemoteClient's decoder bounds the name and checks byte runs before it
// allocates them.
class CDAPCharacterInfo : public CDAPacket {
public:
    CDAPCharacterInfo() : CDAPacket(FLPACKET_SERVER_CHARACTERINFO) {}
    // Pass 1 deletes every non-null record, pass 2 frees the nodes.
    ~CDAPCharacterInfo() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    // Appends a deep copy of every non-null record to dest.
    void CopyRecordsTo(std::list<RPCServerCharacterRecord*>& dest) const;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CDAPCharacterInfo>(outPacket);
    }
    unsigned int SaveFailureCount;                   // CharacterSet::SaveFailureCount
    std::list<RPCServerCharacterRecord*> Records;   // a list<record*> in the original too
};

// ===== end SERVER 0x01..0x1f part 2 =====
