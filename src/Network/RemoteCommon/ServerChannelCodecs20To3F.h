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
// Native SERVER classes 0x20..0x3f, one class per id compiled into both remote DLLs.
// The RC and RS constructors and codecs of every class below differ only in their
// addresses; comments name the RC address first, then RS.
// Constructors write exactly the payload fields the native constructors write.

// --- equipment list: 0x24 SETEQUIPMENT, 0x25 SETCARGO ---

template<unsigned int packetTypeID>
class CServerEquipListPacket : public CServerEquipListPacketBase {
public:
    CServerEquipListPacket() : CServerEquipListPacketBase(packetTypeID) {}
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerEquipListPacket>(outPacket);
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
        return RPCPacketFactory<CServerRequestCreateShipRespPacket>(outPacket);
    }
    unsigned char Success; // +0x20 TODO: response byte semantics; kept raw
    unsigned int ShipID;  // +0x24 TODO: semantics unproven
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
        return RPCPacketFactory<CServerAdjustAttitudePacket>(outPacket);
    }
    unsigned int VibeHandle; // +0x20 TODO: group/vibe id semantics unproven
    float Attitude;        // +0x24 TODO: attitude delta semantics unproven
};

// 0x2f FLPACKET_SERVER_SETREMOVEITEM: RC 06b49e90 / ctor 06b49ed0, RS 06be4970 /
// 06be49b0; the ctor writes +0x20 = 0, +0x24 = +0x28 = -1. Wire: three dwords.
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

// 0x30 SETCASH (RC 06b49d80 / 06b49dc0, RS 06be4840 / 06be4880), 0x3e SETNUMKILLS
// (RC 06b4c530 / 06b4c570, RS 06be7130 / 06be7170), 0x3f SETMISSIONSUCCESSES (RC
// 06b4c5d0 / 06b4c610, RS 06be71d0 / 06be7210): one dword the ctor leaves unset.
using CServerSetCashPacket = CScalarPacket<FLPACKET_SERVER_SETCASH, unsigned int, false>;
using CServerSetNumKillsPacket = CScalarPacket<FLPACKET_SERVER_SETNUMKILLS, unsigned int, false>;
using CServerSetMissionSuccessesPacket = CScalarPacket<FLPACKET_SERVER_SETMISSIONSUCCESSES, unsigned int, false>;

// 0x23 FLPACKET_SERVER_SETSHIPARCH: one dword the ctor zeroes.
using CSetShipArchPacket = CScalarPacket<FLPACKET_SERVER_SETSHIPARCH, unsigned int>;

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
// 06be5250 / 06be5290 (size 0x44). The ctor zeroes position and seeds orientation
// {w=1,0,0,0}; it leaves the two dwords. Wire: dword, dword, position (one 12-byte
// reservation), orientation (one 16-byte reservation), all integer copies (RC
// 06b3a160 / 06b39ec0). The IClient argument is PayloadServerSystemSwitchIn.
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
    unsigned int ShipID; // +0x20 object id (argument +0x00)
    unsigned int JumpObjTypeBits; // +0x24 jump object type bits (argument +0x04)
    Vector Position;         // +0x28
    Quaternion Orientation;  // +0x34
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
        return RPCPacketFactory<CServerExplodeAsteroidMinePacket>(outPacket);
    }
    unsigned int MineID; // +0x20 TODO: object id per contract; semantics unproven
    Vector Position;         // +0x24 TODO: explosion position; semantics unproven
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
        return RPCPacketFactory<CServerItemTractoredPacket>(outPacket);
    }
    unsigned int LootID;   // +0x20 loot object id
    unsigned int ShipID;   // +0x24 tractoring ship id
    unsigned short TractorEquipID; // +0x28 tractor equipment id
    unsigned short UnitsTaken; // +0x2a units taken
};

// 0x2e FLPACKET_SERVER_SETADDITEM: RC factory 06b49e20 / ctor 06b49e60 / dtor 06b3c800,
// RS 06be48e0 / 06be4920 / 06bee710 (size 0x40). The ctor writes only hardpointSize =
// 0, the +0x39 byte = 0 and hardpoint = null; the dtor frees a non-null hardpoint.
// Wire: archID, id, count, health (FLD/FSTP on encode, MOV on decode), raw byte
// equipped, raw byte mission, addResult, hardpointSize, then hardpointSize bytes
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
        return RPCPacketFactory<CServerSetAddItemPacket>(outPacket);
    }
    // RC 06b3cd50 (thiscall, RET 8): when length > 0 and source is non-null, hardpoint =
    // operator new(length + 1) with no null test, copy length + 1 bytes, hardpointSize =
    // length + 1. A previous block is not released.
    void SetHardpoint(const char* source, unsigned int length);
    unsigned int ArchID;         // +0x20 EquipDesc +0x04
    int Count;                   // +0x24 EquipDesc +0x14
    unsigned int HardpointSize;  // +0x28 strlen + 1, 0 for an internal item
    unsigned int AddResult;     // +0x2c IClient::SendServerSetAddItem's addResult
    unsigned int ID;             // +0x30 EquipDesc +0x02, zero-extended
    float Health;                // +0x34 EquipDesc +0x10
    unsigned char Equipped;     // +0x38 EquipDesc +0x0c, raw byte
    unsigned char Mission;      // +0x39 EquipDesc +0x18, raw byte
    char* Hardpoint;             // +0x3c owned, operator new(hardpointSize)
};

// 0x32 FLPACKET_SERVER_REQUESTSPACESCRIPT: RC factory 06b4b950 / ctor 06b4b990 / dtor
// 06b43ed0, RS 06be6470 / 06be64b0 / (own dtor via 06be64f0) (size 0x3c). Retail's ctor
// zeroes +0x20, +0x28..+0x30 and name, sets mode = 1 and leaves nameSize; the port's also
// sets nameSize to 0. The dtor frees a non-null name. Wire: dword, nameSize, then nameSize
// bytes when it is non-zero; +0x28..+0x34 never cross the wire. Retail's RS Decode copies
// the name into name WITHOUT allocating it (name is null from the ctor) and faults; the
// port's Decode skips the name's bytes and keeps name null.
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
    // RC 06b44240 (thiscall, RET 8): when length > 0 and source is non-null, free the old
    // name, name = operator new(length + 1) with no null test, copy length + 1 bytes,
    // nameSize = length + 1.
    void SetName(const char* source, unsigned int length);
    unsigned int ObjectID;   // +0x20 object id (argument +0x000)
    unsigned int NameSize;     // +0x24 strlen + 1
    unsigned int Position[3];  // +0x28 argument +0x108..+0x110, float bits; not on the wire
    unsigned char Mode;        // +0x34 1 unless the argument's +0x114 is 2; not on the wire
    char* Name;                // +0x38 owned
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
        return RPCPacketFactory<CServerSetMissionObjectiveStatePacket>(outPacket);
    }
    unsigned int MissionID;   // +0x20 argument +0x00
    unsigned int ObjectiveIndex;   // +0x24 argument byte +0x04, zero-extended
    unsigned short State; // +0x28 argument word +0x08
};

// 0x34 FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE: RC factory 06b4b530 / ctor 06b4b570 / dtor
// 06b4b5c0, RS 06be6050 / 06be6090 / 06be60e0 (size 0x30). The ctor zeroes textSize and
// textData only; the dtor frees a non-null textData. Wire: dword, dword (the sender
// zero-extends a byte), textSize, textSize bytes of a flattened FmtStr. The IClient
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
    unsigned int MissionID;  // +0x20 mission id (argument +0x00)
    unsigned int ObjectiveIndex;       // +0x24 argument byte +0x20, zero-extended
    unsigned int TextSize;    // +0x28
    unsigned char* TextData;  // +0x2c owned, flattened argument +0x04 FmtStr
};

// The {m_Size, m_Data} member block (a flattened FmtStr) of 0x35 SETMISSIONOBJECTIVES (+0x28,
// +0x30) and 0x29 SETREPUTATION (+0x20, +0x28). The packet ctors zero both dwords inline
// (RS 06be641f..06be6428 / 06be5a90..06be5a99), each block an EH state of its own. The
// destructor RS 06bdabb0 / RC 06b3ede0 frees a non-null m_Data; the packet dtors run it
// inline for B then A after their list (RS 06bdab6a..06bdab8b / 06bdd579..06bdd598), and
// the unwind funclets of both ctors and both dtors call it (RS 06c0a428/433, 06c0a4b8/4c3,
// 06c0a728/733, 06c0a778/783; RC calls at 06b6a79e/7a9, 06b6a95e/969, 06b6aa4e/a59,
// 06b6aa9e/aa9).
struct RPCServerFlatTextBlock {
    RPCServerFlatTextBlock() : Size(0), Data(nullptr) {}
    ~RPCServerFlatTextBlock() {
        if (Data != nullptr) ::operator delete(Data);
    }
    RPCServerFlatTextBlock(const RPCServerFlatTextBlock&) = delete;
    RPCServerFlatTextBlock& operator=(const RPCServerFlatTextBlock&) = delete;
    unsigned int Size;   // +0x00
    unsigned char* Data; // +0x04 owned
};

// One objective of 0x35: operator new(0xc) in the sender (06b36c00) and the decoder
// (06b452f0); state is not initialised by either before it is written.
struct RPCServerMissionObjectiveRecord {
    unsigned char State;  // +0x00 entry +0x18, low byte
    unsigned int Size;    // +0x04 flattened FmtStr size
    unsigned char* Data;  // +0x08 owned, flattened entry FmtStr
};

// 0x35 FLPACKET_SERVER_SETMISSIONOBJECTIVES: RC factory 06b4b880 / ctor 06b4b8c0 / dtor
// 06b44d20, RS 06be63a0 / 06be63e0 / 06bdaad0 (retail size 0x48). The ctor zeroes the two
// blocks and count and builds the record list; the dtor frees every record's data and
// the record, then the members go: the list, Description, Title (block RAII). Wire: missionID,
// count, missionType, Title block, Description block, then, only when count is non-zero, every list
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
        return RPCPacketFactory<CServerSetMissionObjectivesPacket>(outPacket);
    }
    // RC 06b44e20 (thiscall, RET 4): a null record is ignored; otherwise append it and
    // increment count.
    void PushObjective(RPCServerMissionObjectiveRecord* record);
    // RS 06bdac30 (thiscall, RET 4): the index-th record, or null past the end.
    RPCServerMissionObjectiveRecord* ObjectiveAt(unsigned int index) const;
    unsigned int MissionID;  // +0x20 mission id (argument +0x00)
    unsigned int MissionType;       // +0x24 argument byte +0x3c, zero-extended
    RPCServerFlatTextBlock Title; // +0x28 flattened argument +0x0c FmtStr
    RPCServerFlatTextBlock Description; // +0x30 flattened argument +0x24 FmtStr
    unsigned int Count;       // +0x38
    std::list<RPCServerMissionObjectiveRecord*> Objectives; // retail +0x3c..+0x44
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
        return RPCPacketFactory<CServerRepairObjectPacket>(outPacket);
    }
    unsigned int ObjectID; // +0x20 Dump label "Object ID"
    unsigned int EquipID;  // +0x24 Dump label "Equip ID"; the sender zero-extends a word
    int Points;            // +0x28 Dump label "Points", printed signed
};

// 0x2d FLPACKET_SERVER_CREATECOUNTER: RC factory 06b4aa70 / ctor 06b4aab0, RS
// 06be5590 / 06be55d0 (size 0x68). The ctor zeroes every dword, seeds subObjID with
// Common's SUBOBJ_ID_NONE and Orientation with {w=1,0,0,0}. Wire: four dwords, word,
// Orientation (one 16-byte reservation), three Vectors (one 12-byte reservation
// each), all integer copies (RC 06b39ec0 / 06b3a160). The sender's argument is
// ServerCreateProjectileInfo (CreateInfo.h); member comments name its field.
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
    unsigned int ArchetypeNickname; // +0x20 info +0x04
    unsigned int ObjID;             // +0x24 info +0x00
    unsigned int OwnerPlayer;        // +0x28 info +0x44 (TODO: semantics unproven)
    unsigned int OwnerID;           // +0x2c info +0x08
    unsigned short SubObjID;        // +0x30 info +0x0c
    Quaternion Orientation;         // +0x34 info +0x1c
    Vector Position;                // +0x44 info +0x10
    Vector Velocity;                // +0x50 info +0x2c
    Vector AngularVelocity;              // +0x5c info +0x38 (TODO: semantics unproven)
};

// 0x37 FLPACKET_SERVER_CREATEGUIDED: RC factory 06b4a420 / ctor 06b4a460, RS
// 06be4f20 / 06be4f60 (size 0x58). The ctor writes only position = 0 and
// orientation = {w=1,0,0,0}. Wire: u16 Archetype::LargeIDToSmallID(nickname),
// ownerID, u16 subObjID, targetID, u16 targetSubObjID, objID, position (12 bytes),
// then x, y, z, w each as (s8)ftol(f * 127.0). ownerPlayer never crosses the wire:
// the decoder zeroes it. The argument struct is ServerCreateGuidedInfo.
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
    unsigned int OwnerPlayer;        // +0x20 info +0x2c, not on the wire
    unsigned int ArchetypeNickname; // +0x24 info +0x28
    unsigned int OwnerID;           // +0x28 info +0x30
    unsigned short SubObjID;        // +0x2c info +0x34
    unsigned int TargetID;          // +0x30 info +0x20
    unsigned short TargetSubObjID;  // +0x34 info +0x24
    unsigned int ObjID;             // +0x38 info +0x00
    Vector Position;                // +0x3c info +0x04
    Quaternion Orientation;         // +0x48 info +0x10
};

// --- 0x28 CREATELOOT ---

// One loot record, the value of a VC6 std::list node (operator new(0x50): next, prev,
// then these 0x48 bytes; RC 06b44b40 / 06b44bd0, RS 06bde900). The sender fills it from
// a ServerLootDesc (CreateInfo.h), the RS receiver copies it back into one.
struct RPCServerLootRecord {
    unsigned int LootID;            // +0x00 desc +0x00
    unsigned int ContentsNickname;  // +0x04 desc +0x04; a small id (u16) on the wire
    float ContentsHitPts;           // +0x08 desc +0x08
    unsigned short Units;           // +0x0c desc +0x0c, low word
    unsigned int ContainerNickname; // +0x10 desc +0x10; a small id (u16) on the wire
    float HitPts;                   // +0x14 desc +0x14
    unsigned int NameOverride;      // +0x18 desc +0x18
    Vector Position;                // +0x1c desc +0x1c
    Vector Velocity;                // +0x28 desc +0x38
    Quaternion Orientation;         // +0x34 desc +0x28, x and y swapped by the sender
    unsigned char MarkedBy;        // +0x44 desc +0x46
    unsigned char Temporary;       // +0x45 desc +0x45
};

// 0x28 FLPACKET_SERVER_CREATELOOT: RC factory 06b4ada0 / ctor 06b4ade0 / dtor 06b4ae90,
// RS 06be58c0 / 06be5900 (retail size 0x34). The ctor zeroes ownerID and kind and builds
// the list. Wire: ownerID, byte kind, byte list size, then per record lootID, u16 small
// id of contentsNickname, contentsHitPts (FLD/FSTP), u16 units, u16 small id of
// containerNickname, hitPts (FLD/FSTP), nameOverride, position, and ONLY in single player
// velocity and orientation, then the two bytes. Retail keeps a VC6 std::list inline
// (+0x28 allocator byte, +0x2c head, +0x30 size); the port keeps this toolchain's
// std::list of the same records, so sizeof differs from retail (not a cross-module type).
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
    // RC 06b44b40 (thiscall, RET 4): append a copy of record.
    void AddLoot(const RPCServerLootRecord& record);
    unsigned int OwnerID; // +0x20 request +0x00
    unsigned char Kind;   // +0x24 request +0x04, low byte
    std::list<RPCServerLootRecord> Loot; // retail +0x28..+0x30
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
// 0x10. Encode recomputes flags, then: flags, target, affiliation when present, the
// display name (byte length, length * 2 bytes) and the two flattened FmtStr blocks when
// present, then on an MP server the attitude float (FLD/FSTP), otherwise the relation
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
        return RPCPacketFactory<CServerSetReputationPacket>(outPacket);
    }
    // RC 06b3f670 (thiscall, RET 8): when source is non-null and length > 0, displayName =
    // operator new((length + 1) * 4) with no null test, (length + 1) * 2 bytes copied,
    // displayNameLength = length + 1. A previous block is not released.
    void SetDisplayName(const wchar_t* source, unsigned int length);
    RPCServerFlatTextBlock NameA;  // +0x20 flattened argument +0x18 FmtStr
    RPCServerFlatTextBlock NameB;  // +0x28 flattened argument +0x30 FmtStr
    float Attitude;                 // +0x30 argument +0x04
    unsigned int MaskAffiliation;   // +0x34 ctor 1
    unsigned int MaskNames;         // +0x38 ctor 2
    unsigned int MaskDisplayName;   // +0x3c ctor 4
    unsigned int MaskRelationsByte; // +0x40 ctor 8
    unsigned int MaskRelationsWord; // +0x44 ctor 0x10
    std::list< ::Reputation::Relation*> Relations; // retail +0x48..+0x50, owned values
    unsigned char Flags;            // +0x54
    unsigned int Target;            // +0x58 argument +0x00, Dump label "Target"
    unsigned int Affiliation;       // +0x5c argument +0x08, Dump label "Affiliation"; ctor -1
    int DisplayNameLength;          // +0x60 wide characters, terminator included
    wchar_t* DisplayName;           // +0x64 owned
};

// 0x2b FLPACKET_SERVER_SETGROUPFEELINGS: RC factory 06b49f20 / ctor 06b49f60 / dtor
// 06b43870, RS 06be4a00 / 06be4a40 / (06bdcf40) (retail size 0x34). The ctor zeroes name
// and nameSize and builds the list. Wire (encoder): nameSize, nameSize bytes when it is
// non-zero, then, when the low word of the list size is non-zero, per non-null relation
// Feeling (FLD/FSTP), GroupId. The encoder never writes a count, but the decoder reads a
// u16 count after the name: retail's two sides disagree, reproduced on purpose. Retail
// keeps a VC6 std::list inline (+0x28 allocator byte, +0x2c head, +0x30 size).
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
    // RC 06b43920 (thiscall, RET 8): free the old name, name = operator new(size) with no
    // null test, strncpy(name, source, size), nameSize = size.
    void SetName(const char* source, unsigned int size);
    char* Name;              // +0x20 owned
    unsigned int NameSize;   // +0x24 strlen + 1
    std::list< ::Reputation::Relation*> Relations; // retail +0x28..+0x30, owned values
};

// 0x2c FLPACKET_SERVER_CREATEMINE: RC factory 06b4a9a0 / ctor 06b4a9e0, RS 06be54c0 /
// 06be5500 (size 0x68). The ctor zeroes every field and seeds orientation {w=1,0,0,0};
// unlike 0x2d it leaves subObjID 0. Wire: objID, u16 small id of archetypeNickname,
// ownerID, u16 subObjID, position, and ONLY in single player orientation, velocity,
// angularVelocity, all integer copies (RC 06b3a160 / 06b39ec0). ownerPlayer never crosses the
// wire; the decoder zeroes it. The argument is ServerCreateProjectileInfo.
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
    unsigned int ObjID;             // +0x20 info +0x00
    unsigned int ArchetypeNickname; // +0x24 info +0x04
    unsigned int OwnerID;           // +0x28 info +0x08
    unsigned short SubObjID;        // +0x2c info +0x0c
    Quaternion Orientation;         // +0x30 info +0x1c
    Vector Position;                // +0x40 info +0x10
    Vector Velocity;                // +0x4c info +0x2c
    Vector AngularVelocity;              // +0x58 info +0x38 (TODO: semantics unproven)
    unsigned int OwnerPlayer;        // +0x64 info +0x44, not on the wire
};

// 0x3d FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE: RC factory 06b4cf60 / ctor 06b4cfa0 /
// dtor 06b45490 (sets its vtable, then the equipment base dtor 06b4f860), RS 06be7b80 /
// 06be7bc0 / 06bda7c0 (size 0x2c). The ctor zeroes the handle, flag and objectID. Wire:
// objectID, raw byte flag, then the equipment list (06b4f8d0 / 06b4fb10).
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
    unsigned char Flag;    // +0x24 IClient::SendServerRemoteObjectCargoUpdate flag, raw byte
    unsigned int ObjectID; // +0x28 IClient::SendServerRemoteObjectCargoUpdate objectID
};

// ===== end SERVER 0x20..0x3f =====
