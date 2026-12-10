// The server packet classes of ids 0x20..0x3f (defined in ServerChannelCodecs20To3F.cpp and
// EquipmentCodecs.cpp).
//
// Not standalone: included at the end of ServerChannelCodecs.h, whose includes and
// declarations it relies on.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#pragma once

#include "ServerChannelCodecs.h"

// ===== SERVER 0x20..0x3f =====
// SERVER classes 0x20..0x3f, one class per id, compiled into both remote DLLs with the
// same bodies.
// Constructors write exactly the payload fields the original constructors write.

// --- equipment list: 0x24 SETEQUIPMENT, 0x25 SETCARGO ---

template<unsigned int packetTypeID>
class CServerEquipListPacket : public CServerEquipListPacketBase {
public:
    CServerEquipListPacket() : CServerEquipListPacketBase(packetTypeID) {}
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerEquipListPacket>(outPacket);
    }
};

using CServerSetEquipmentPacket = CServerEquipListPacket<FLPACKET_SERVER_SETEQUIPMENT>;
using CServerSetCargoPacket = CServerEquipListPacket<FLPACKET_SERVER_SETCARGO>;

// 0x21 FLPACKET_SERVER_SYSTEM_SWITCH_OUT: two dwords, the constructor writes neither.
using CServerSystemSwitchOutPacket = CDwordPairPacket<FLPACKET_SERVER_SYSTEM_SWITCH_OUT>;

// 0x27 FLPACKET_SERVER_REQUESTCREATESHIPRESP: the constructor writes no payload field.
// Wire: raw byte, dword.
class CServerRequestCreateShipRespPacket : public CDAPacket {
public:
    CServerRequestCreateShipRespPacket() : CDAPacket(FLPACKET_SERVER_REQUESTCREATESHIPRESP) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerRequestCreateShipRespPacket>(outPacket);
    }
    // IServerImpl::RequestCreateShip's result as a byte, and the new ship's id.
    unsigned char Success;
    unsigned int ShipID;
};

// 0x2a FLPACKET_SERVER_ADJUSTATTITUDE: the constructor writes no payload field. Wire: dword,
// float (moved as a float on encode, as an integer on decode).
class CServerAdjustAttitudePacket : public CDAPacket {
public:
    CServerAdjustAttitudePacket() : CDAPacket(FLPACKET_SERVER_ADJUSTATTITUDE) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerAdjustAttitudePacket>(outPacket);
    }
    unsigned int VibeHandle; // group or vibe id; meaning not known
    float Attitude;        // attitude change; meaning not known
};

// 0x2f FLPACKET_SERVER_SETREMOVEITEM: the constructor writes Field_0x00 = 0,
// Field_0x04 = Field_0x08 = -1. Wire: three dwords.
class CServerSetRemoveItemPacket : public CDwordTriplePacket<FLPACKET_SERVER_SETREMOVEITEM> {
public:
    CServerSetRemoveItemPacket() {
        Field_0x00 = 0;
        Field_0x04 = 0xffffffff;
        Field_0x08 = 0xffffffff;
    }
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerSetRemoveItemPacket>(outPacket);
    }
};

// 0x30 SETCASH, 0x3e SETNUMKILLS, 0x3f SETMISSIONSUCCESSES: one dword the constructor
// leaves unset.
using CServerSetCashPacket = CScalarPacket<FLPACKET_SERVER_SETCASH, unsigned int, false>;
using CServerSetNumKillsPacket = CScalarPacket<FLPACKET_SERVER_SETNUMKILLS, unsigned int, false>;
using CServerSetMissionSuccessesPacket = CScalarPacket<FLPACKET_SERVER_SETMISSIONSUCCESSES, unsigned int, false>;

// 0x23 FLPACKET_SERVER_SETSHIPARCH: one dword the ctor zeroes.
using CSetShipArchPacket = CScalarPacket<FLPACKET_SERVER_SETSHIPARCH, unsigned int>;

// 0x39 FLPACKET_SERVER_SCANNOTIFY: two dwords, the constructor writes neither.
using CServerScanNotifyPacket = CDwordPairPacket<FLPACKET_SERVER_SCANNOTIFY>;

// 0x20 GFMISSIONVENDORACCEPTANCE and 0x26 GFUPDATECHAR: the same code as 0x1a
// GFSCRIPTBEHAVIOR in both DLLs; the constructors differ only in store order.
using CServerGFMissionVendorAcceptancePacket = CServerBlobPacket<FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE>;
using CServerGFUpdateCharPacket = CServerBlobPacket<FLPACKET_SERVER_GFUPDATECHAR>;

// 0x22 FLPACKET_SERVER_SYSTEM_SWITCH_IN. The constructor zeroes Position and seeds
// Orientation {w=1,0,0,0}; it leaves the two dwords. Wire: dword, dword, Position (one
// 12-byte reservation), Orientation (one 16-byte reservation), all integer copies. The
// IClient argument is PayloadServerSystemSwitchIn.
class CServerSystemSwitchInPacket : public CDAPacket {
public:
    CServerSystemSwitchInPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerSystemSwitchInPacket>(outPacket);
    }
    unsigned int ShipID; // object id
    unsigned int JumpObjTypeBits; // jump object type bits
    Vector Position;
    Quaternion Orientation;
};

// 0x31 FLPACKET_SERVER_EXPLODEASTEROIDMINE. The constructor zeroes all four dwords. Wire:
// dword, then the Vector as one 12-byte reservation (integer copy).
class CServerExplodeAsteroidMinePacket : public CDAPacket {
public:
    CServerExplodeAsteroidMinePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerExplodeAsteroidMinePacket>(outPacket);
    }
    // The fields of MineExplosion (IClientArgs.h): the mine's id, then its explosion offset
    // (the direction scaled by CSrvMedMine's explosion offset).
    unsigned int MineID;
    Vector Position;
};

// 0x38 FLPACKET_SERVER_ITEMTRACTORED. The constructor zeroes every field. Wire: dword,
// dword, word, word. The IClient argument is PayloadServerItemTractored.
class CServerItemTractoredPacket : public CDAPacket {
public:
    CServerItemTractoredPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerItemTractoredPacket>(outPacket);
    }
    unsigned int LootID;   // loot object id
    unsigned int ShipID;   // tractoring ship id
    unsigned short TractorEquipID; // tractor equipment id
    unsigned short UnitsTaken;
};

// 0x2e FLPACKET_SERVER_SETADDITEM. The constructor writes only HardpointSize = 0,
// Mission = 0 and Hardpoint = null; the destructor frees a non-null Hardpoint. Wire:
// ArchID, ID, Count, Health (moved as a float on encode, as an integer on decode), raw
// byte Equipped, raw byte Mission, AddResult, HardpointSize, then HardpointSize bytes only
// when it is non-zero. Decode differs between the DLLs (see the .cpp).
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
        return RPCPacketFactory<CServerSetAddItemPacket>(outPacket);
    }
    // When length > 0 and source is non-null: Hardpoint = operator new(length + 1) with no
    // null test, copy length + 1 bytes, HardpointSize = length + 1. A previous block is not
    // released.
    void SetHardpoint(const char* source, unsigned int length);
    unsigned int ArchID;         // EquipDesc::ArchID
    int Count;                   // EquipDesc::Count
    unsigned int HardpointSize;  // strlen + 1, 0 for an internal item
    unsigned int AddResult;     // IClient::SendServerSetAddItem's addResult
    unsigned int ID;             // EquipDesc::ID, zero-extended
    float Health;                // EquipDesc::Health
    unsigned char Equipped;     // EquipDesc::Equipped, raw byte
    unsigned char Mission;      // EquipDesc::Mission, raw byte
    char* Hardpoint;             // owned, operator new(HardpointSize)
};

// 0x32 FLPACKET_SERVER_REQUESTSPACESCRIPT. The original constructor zeroes ObjectID,
// Position and Name, sets Mode = 1 and leaves NameSize; here it also sets NameSize to 0.
// The destructor frees a non-null Name. Wire: dword, NameSize, then NameSize bytes when it
// is non-zero; Position and Mode never cross the wire. RemoteServer's original Decode copies
// the name into Name without allocating it (Name is null from the constructor) and faults;
// here Decode skips the name's bytes and keeps Name null.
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
        return RPCPacketFactory<CServerRequestSpaceScriptPacket>(outPacket);
    }
    // When length > 0 and source is non-null: free the previous Name, Name = operator
    // new(length + 1) with no null test, copy length + 1 bytes, NameSize = length + 1.
    void SetName(const char* source, unsigned int length);
    unsigned int ObjectID;   // object id
    unsigned int NameSize;     // strlen + 1
    // The argument's PosXBits..PosZBits, float bits; not on the wire.
    unsigned int Position[3];
    unsigned char Mode;        // 1 unless the argument's CameraMode is 2; not on the wire
    char* Name;                // owned
};

// 0x33 FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE: the constructor writes no payload field.
// Wire: dword, dword (the sender zero-extends a byte), word. The IClient argument is
// ServerMissionObjectiveStateInfo.
class CServerSetMissionObjectiveStatePacket : public CDAPacket {
public:
    CServerSetMissionObjectiveStatePacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerSetMissionObjectiveStatePacket>(outPacket);
    }
    unsigned int MissionID;
    unsigned int ObjectiveIndex;   // the argument's byte, zero-extended
    unsigned short State; // the argument's State as a word
};

// 0x34 FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE. The constructor zeroes TextSize and
// TextData only; the destructor frees a non-null TextData. Wire: dword, dword (the sender
// zero-extends a byte), TextSize, TextSize bytes of a flattened FmtStr. The IClient
// argument is ServerReplaceMissionObjectiveInfo.
class CServerReplaceMissionObjectivePacket : public CDAPacket {
public:
    CServerReplaceMissionObjectivePacket()
        : CDAPacket(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE), TextSize(0), TextData(nullptr) {}
    ~CServerReplaceMissionObjectivePacket() override;
    CServerReplaceMissionObjectivePacket(const CServerReplaceMissionObjectivePacket&) = delete;
    CServerReplaceMissionObjectivePacket& operator=(
        const CServerReplaceMissionObjectivePacket&) = delete;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerReplaceMissionObjectivePacket>(outPacket);
    }
    unsigned int MissionID;  // mission id
    unsigned int ObjectiveIndex;       // the argument's byte, zero-extended
    unsigned int TextSize;
    unsigned char* TextData;  // owned, the argument's Text flattened
};

// The {Size, Data} member block (a flattened FmtStr) of 0x35 SETMISSIONOBJECTIVES (Title,
// Description) and 0x29 SETREPUTATION (NameA, NameB). The packet constructors zero both
// dwords inline, each block an unwind state of its own. The destructor frees a non-null
// Data; the packet destructors run it inline for the second block, then the first, after
// their list, and the unwind handlers of both constructors and both destructors call it.
struct RPCServerFlatTextBlock {
    RPCServerFlatTextBlock() : Size(0), Data(nullptr) {}
    ~RPCServerFlatTextBlock() {
        if (Data != nullptr) ::operator delete(Data);
    }
    RPCServerFlatTextBlock(const RPCServerFlatTextBlock&) = delete;
    RPCServerFlatTextBlock& operator=(const RPCServerFlatTextBlock&) = delete;
    unsigned int Size;
    unsigned char* Data; // owned
};

// One objective of 0x35, allocated with operator new in the sender and the decoder; State
// is not initialised by either before it is written.
struct RPCServerMissionObjectiveRecord {
    unsigned char State;  // the entry's State, low byte
    unsigned int Size;    // flattened FmtStr size
    unsigned char* Data;  // owned, the entry's Text flattened
};

// 0x35 FLPACKET_SERVER_SETMISSIONOBJECTIVES. The constructor zeroes the two blocks and
// Count and builds the record list; the destructor frees every record's data and the
// record, then the members go: the list, Description, Title (block RAII). Wire: MissionID,
// Count, MissionType, Title block, Description block, then, only when Count is non-zero,
// every list record as byte State, dword Size, Size bytes. The original keeps its
// std::list of record pointers inline; here it is this toolchain's std::list of the same
// record pointers, so sizeof differs from the original (not a cross-module type).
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
        return RPCPacketFactory<CServerSetMissionObjectivesPacket>(outPacket);
    }
    // A null record is ignored; otherwise append it and increment Count.
    void PushObjective(RPCServerMissionObjectiveRecord* record);
    // The index-th record, or null past the end.
    RPCServerMissionObjectiveRecord* ObjectiveAt(unsigned int index) const;
    unsigned int MissionID;  // mission id
    unsigned int MissionType;       // the argument's byte, zero-extended
    RPCServerFlatTextBlock Title; // the argument's Title flattened
    RPCServerFlatTextBlock Description; // the argument's Description flattened
    unsigned int Count;
    std::list<RPCServerMissionObjectiveRecord*> Objectives;
};

// 0x3c FLPACKET_SERVER_REPAIROBJECT. The constructor zeroes the three dwords. Wire: three
// dwords. One of the few classes with its own Dump.
class CServerRepairObjectPacket : public CDAPacket {
public:
    CServerRepairObjectPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerRepairObjectPacket>(outPacket);
    }
    unsigned int ObjectID; // Dump label "Object ID"
    unsigned int EquipID;  // Dump label "Equip ID"; the sender zero-extends a word
    int Points;            // Dump label "Points", printed signed
};

// 0x2d FLPACKET_SERVER_CREATECOUNTER. The constructor zeroes every dword, seeds SubObjID
// with Common's SUBOBJ_ID_NONE and Orientation with {w=1,0,0,0}. Wire: four dwords, word,
// Orientation (one 16-byte reservation), three Vectors (one 12-byte reservation each), all
// integer copies. The sender's argument is ServerCreateProjectileInfo (CreateInfo.h); each
// member takes its field of the same name.
class CServerCreateCounterPacket : public CDAPacket {
public:
    CServerCreateCounterPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerCreateCounterPacket>(outPacket);
    }
    unsigned int ArchetypeNickname;
    unsigned int ObjID;
    unsigned int OwnerPlayer;        // meaning not known
    unsigned int OwnerID;
    unsigned short SubObjID;
    Quaternion Orientation;
    Vector Position;
    Vector Velocity;
    Vector AngularVelocity;              // meaning not known
};

// 0x37 FLPACKET_SERVER_CREATEGUIDED. The constructor writes only Position = 0 and
// Orientation = {w=1,0,0,0}. Wire: u16 Archetype::LargeIDToSmallID(ArchetypeNickname),
// OwnerID, u16 SubObjID, TargetID, u16 TargetSubObjID, ObjID, Position (12 bytes), then x,
// y, z, w each as (s8)ftol(f * 127.0). OwnerPlayer never crosses the wire: the decoder
// zeroes it. The argument struct is ServerCreateGuidedInfo; each member takes its field
// of the same name.
class CServerCreateGuidedPacket : public CDAPacket {
public:
    CServerCreateGuidedPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerCreateGuidedPacket>(outPacket);
    }
    unsigned int OwnerPlayer;        // not on the wire
    unsigned int ArchetypeNickname;
    unsigned int OwnerID;
    unsigned short SubObjID;
    unsigned int TargetID;
    unsigned short TargetSubObjID;
    unsigned int ObjID;
    Vector Position;
    Quaternion Orientation;
};

// --- 0x28 CREATELOOT ---

// One loot record, the value of a std::list node. The sender fills it from a
// ServerLootDesc (CreateInfo.h), each member from the field of the same name;
// RemoteServer's receiver copies it back into one.
struct RPCServerLootRecord {
    unsigned int LootID;
    unsigned int ContentsNickname;  // a small id (u16) on the wire
    float ContentsHitPts;
    unsigned short Units;           // the desc's low word
    unsigned int ContainerNickname; // a small id (u16) on the wire
    float HitPts;
    unsigned int NameOverride;
    Vector Position;
    Vector Velocity;
    Quaternion Orientation;         // x and y swapped by the sender
    unsigned char MarkedBy;
    unsigned char Temporary;
};

// 0x28 FLPACKET_SERVER_CREATELOOT. The constructor zeroes OwnerID and Kind and builds the
// list. Wire: OwnerID, byte Kind, byte list size, then per record LootID, u16 small id of
// ContentsNickname, ContentsHitPts, u16 Units, u16 small id of ContainerNickname, HitPts,
// NameOverride, Position, and only in single player Velocity and Orientation, then the two
// bytes. The original keeps its own std::list inline; here it is this toolchain's std::list
// of the same records, so sizeof differs from the original (not a cross-module type).
class CServerCreateLootPacket : public CDAPacket {
public:
    CServerCreateLootPacket() : CDAPacket(FLPACKET_SERVER_CREATELOOT), OwnerID(0), Kind(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerCreateLootPacket>(outPacket);
    }
    // Append a copy of record.
    void AddLoot(const RPCServerLootRecord& record);
    unsigned int OwnerID; // the request's OwnerID
    unsigned char Kind;   // the request's Kind, low byte
    std::list<RPCServerLootRecord> Loot;
};

// --- relation lists: 0x29 SETREPUTATION, 0x2b SETGROUPFEELINGS ---

// One body for both packets: for every non-null relation of source, operator new with no
// null test, Feeling then GroupID copied as integers, appended to dest.
void RPCServerRelationListAppendCopy(std::list< ::Reputation::Relation*>& dest,
    const std::list< ::Reputation::Relation*>& source);

// 0x29 FLPACKET_SERVER_SETREPUTATION, with its own Dump. The five presence masks are
// packet fields the constructor seeds with 1, 2, 4, 8 and 0x10. Encode recomputes Flags,
// then: Flags, Target, Affiliation when present, the display name (byte length, length * 2
// bytes) and the two flattened FmtStr blocks when present, then on a multiplayer server
// the Attitude float, otherwise the relation count (a byte or a word) and per relation
// Feeling, GroupID. The decoder reads Attitude when not in single player, the relations
// when in single player. The original keeps its own std::list inline; here it is this
// toolchain's std::list of the same pointers, so sizeof differs from the original.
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
        return RPCPacketFactory<CServerSetReputationPacket>(outPacket);
    }
    // When source is non-null and length > 0: DisplayName = operator new((length + 1) * 4)
    // with no null test, (length + 1) * 2 bytes copied, DisplayNameLength = length + 1. A
    // previous block is not released.
    void SetDisplayName(const wchar_t* source, unsigned int length);
    RPCServerFlatTextBlock NameA;  // the argument's NameA flattened
    RPCServerFlatTextBlock NameB;  // the argument's NameB flattened
    float Attitude;
    unsigned int MaskAffiliation;   // constructor 1
    unsigned int MaskNames;         // constructor 2
    unsigned int MaskDisplayName;   // constructor 4
    unsigned int MaskRelationsByte; // constructor 8
    unsigned int MaskRelationsWord; // constructor 0x10
    std::list< ::Reputation::Relation*> Relations; // owned values
    unsigned char Flags;
    unsigned int Target;            // the argument's VibeHandle, Dump label "Target"
    unsigned int Affiliation;       // Dump label "Affiliation"; constructor -1
    int DisplayNameLength;          // wide characters, terminator included
    wchar_t* DisplayName;           // owned
};

// 0x2b FLPACKET_SERVER_SETGROUPFEELINGS. The constructor zeroes Name and NameSize and
// builds the list. Wire (encoder): NameSize, NameSize bytes when it is non-zero, then,
// when the low word of the list size is non-zero, per non-null relation Feeling, GroupID.
// The encoder never writes a count, but the decoder reads a u16 count after the name: the
// original's two sides disagree, reproduced on purpose. The original keeps its own std::list
// inline.
class CServerSetGroupFeelingsPacket : public CDAPacket {
public:
    CServerSetGroupFeelingsPacket() : CDAPacket(FLPACKET_SERVER_SETGROUPFEELINGS), Name(nullptr), NameSize(0) {}
    ~CServerSetGroupFeelingsPacket() override;
    CServerSetGroupFeelingsPacket(const CServerSetGroupFeelingsPacket&) = delete;
    CServerSetGroupFeelingsPacket& operator=(const CServerSetGroupFeelingsPacket&) = delete;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerSetGroupFeelingsPacket>(outPacket);
    }
    // Free the previous Name, Name = operator new(size) with no null test, strncpy(Name, source,
    // size), NameSize = size.
    void SetName(const char* source, unsigned int size);
    char* Name;              // owned
    unsigned int NameSize;   // strlen + 1
    std::list< ::Reputation::Relation*> Relations; // owned values
};

// 0x2c FLPACKET_SERVER_CREATEMINE. The constructor zeroes every field and seeds
// Orientation {w=1,0,0,0}; unlike 0x2d it leaves SubObjID 0. Wire: ObjID, u16 small id of
// ArchetypeNickname, OwnerID, u16 SubObjID, Position, and only in single player
// Orientation, Velocity, AngularVelocity, all integer copies. OwnerPlayer never crosses
// the wire; the decoder zeroes it. The argument is ServerCreateProjectileInfo; each member
// takes its field of the same name.
class CServerCreateMinePacket : public CDAPacket {
public:
    CServerCreateMinePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerCreateMinePacket>(outPacket);
    }
    unsigned int ObjID;
    unsigned int ArchetypeNickname;
    unsigned int OwnerID;
    unsigned short SubObjID;
    Quaternion Orientation;
    Vector Position;
    Vector Velocity;
    Vector AngularVelocity;              // meaning not known
    unsigned int OwnerPlayer;        // not on the wire
};

// 0x3d FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE. The constructor zeroes the handle, Flag and
// ObjectID. Wire: ObjectID, raw byte Flag, then the equipment list.
class CServerRemoteObjectCargoUpdatePacket : public CServerEquipListPacketBase {
public:
    CServerRemoteObjectCargoUpdatePacket()
        : CServerEquipListPacketBase(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE), Flag(0), ObjectID(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerRemoteObjectCargoUpdatePacket>(outPacket);
    }
    unsigned char Flag;    // IClient::SendServerRemoteObjectCargoUpdate flag, raw byte
    unsigned int ObjectID; // IClient::SendServerRemoteObjectCargoUpdate objectID
};

// ===== end SERVER 0x20..0x3f =====
