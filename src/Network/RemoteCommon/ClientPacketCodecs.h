// The packet classes of the CLIENT channel (channel 3: what a client sends to the server), shared
// by RemoteClient.dll and remoteserver.dll and defined in ClientPacketCodecs.cpp.
//
// The packet classes keep each retail sender's ownership contract, with native C++ containers
// instead of VC6 layouts.
//
// Retail: RemoteClient.dll and remoteserver.dll.

#pragma once

#include "RPCWireStream.h"
#include "EquipmentCodecs.h" // One shared owning equipment handle and packet base.
#include "Common/Archetype.h" // Canonical CollisionGroupDesc.
#include "Common/INIReader.h" // Vector; packet fields use native C++ containers.
#include "Common/PhySys.h" // Quaternion; shared Common math type.
#include "Server/IServerTypes.h" // CHARACTER_ID has one canonical declaration.
#include <list>

using CRequestChangeCashPacket = CScalarPacket<FLPACKET_CLIENT_REQCHANGECASH, int, false>;
using CRequestSetCashPacket = CScalarPacket<FLPACKET_CLIENT_REQSETCASH, int, false>;

class CSaveGamePacket : public CDAPacket {
public:
    CSaveGamePacket();
    ~CSaveGamePacket() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void CopyDescription(const wchar_t* source, unsigned int count);
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CSaveGamePacket>(outPacket);
    }
    CharacterID CharID;
    // Zero from the constructor (retail leaves both uninitialised).
    wchar_t* Description;
    unsigned int DescriptionCount;
};

class CTradeResponsePacket : public CDAPacket {
public:
    CTradeResponsePacket();
    ~CTradeResponsePacket() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void CopyData(const unsigned char* source, unsigned int size);
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CTradeResponsePacket>(outPacket);
    }
    unsigned int DataSize;
    unsigned char* Data;
};

class CMissionResponsePacket : public CDAPacket {
public:
    CMissionResponsePacket() : CDAPacket(FLPACKET_CLIENT_MISSIONRESPONSE) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CMissionResponsePacket>(outPacket);
    }
    // TODO: recover the semantic name of the first native DWORD argument.
    unsigned int OfferID;
    unsigned long OfferKind;
    unsigned char Accepted;
};

using CGFSelectObjectPacket = CScalarPacket<FLPACKET_CLIENT_GFSELECTOBJECT, unsigned int, false>;
using CAbortMissionPacket = CScalarPacket<FLPACKET_CLIENT_ABORT_MISSION, unsigned int, false>;
using CRTCDonePacket = CScalarPacket<FLPACKET_CLIENT_RTCDONE, unsigned int>;
using CMissionSaveBPacket = CScalarPacket<FLPACKET_CLIENT_MISSIONSAVEB, unsigned int, false>;

using CLaunchCompletePacket = CDwordPairPacket<FLPACKET_CLIENT_LAUNCHCOMPLETE>;
using CJumpInCompletePacket = CDwordPairPacket<FLPACKET_CLIENT_JUMPINCOMPLETE, true>;
using CGFGoodSellPacket = CDwordTriplePacket<FLPACKET_CLIENT_GFGOODSELL>;
using CHailPacket = CDwordTriplePacket<FLPACKET_CLIENT_HAIL, true>;
using CGFGoodBuyPacket = CDwordQuadPacket<FLPACKET_CLIENT_GFGOODBUY>;
using CCommCompletePacket = CDwordQuadPacket<FLPACKET_CLIENT_COMMCOMPLETE>;

using CDockPacket = CScalarPacket<FLPACKET_CLIENT_DOCK, unsigned int, false>;
using CCargoScanPacket = CDwordPairPacket<FLPACKET_CLIENT_CARGOSCAN>;
using CGFGoodVaporizedPacket = CDwordTriplePacket<FLPACKET_CLIENT_GFGOODVAPORIZED>;

class CMunitionCollisionPacket : public CDAPacket {
public:
    CMunitionCollisionPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CMunitionCollisionPacket>(outPacket);
    }
    // TODO: semantic names of the neutral native fields are not yet proven.
    unsigned int ProjectileArchID;
    unsigned int AttackerID;
    unsigned int ObjectID;
    unsigned short SubObjID;
    Vector HitPosition;
};

class CObjectCollisionPacket : public CDAPacket {
public:
    CObjectCollisionPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CObjectCollisionPacket>(outPacket);
    }
    // TODO: semantic names of the neutral native fields are not yet proven.
    unsigned int TargetObjectID;
    unsigned short TargetSubObjID;
    unsigned int ObjectID;
    unsigned short SubObjID;
    float Damage;
};

class CBadlandsObjectCollisionPacket : public CDAPacket {
public:
    CBadlandsObjectCollisionPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CBadlandsObjectCollisionPacket>(outPacket);
    }
    // TODO: semantic names of the neutral native fields are not yet proven.
    unsigned int BadLandsObjID;
    unsigned short SubObjID;
    unsigned int ObjectID;
};

class CMineAsteroidPacket : public CDAPacket {
public:
    CMineAsteroidPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CMineAsteroidPacket>(outPacket);
    }
    unsigned int SystemID;
    Vector Position;
    unsigned int LootID;
    unsigned int SecondaryLoot;
    unsigned int Quantity;
};

class CSetManeuverPacket : public CDAPacket {
public:
    CSetManeuverPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CSetManeuverPacket>(outPacket);
    }
    // TODO: semantic names of the neutral native fields are not yet proven.
    unsigned int ShipFrom;
    unsigned int ObjectID;
    unsigned int ManeuverID;
};

class CRequestEventPacket : public CDAPacket {
public:
    CRequestEventPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CRequestEventPacket>(outPacket);
    }
    // TODO: semantic names of the neutral native fields are not yet proven.
    unsigned char EventType;
    unsigned int ShipID;
    unsigned int TargetID;
    unsigned int SecondID;
    unsigned char Flag;    // IServer::RequestEvent's flag
};

class CRequestCancelPacket : public CDAPacket {
public:
    CRequestCancelPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CRequestCancelPacket>(outPacket);
    }
    // TODO: semantic names of the neutral native fields are not yet proven.
    unsigned char EventType;
    unsigned int ShipID;
    unsigned int TargetID;
    unsigned char Field_0x0c; // +0x0c  <- IServer::RequestCancel Arg3 (byte); lands in DOCK_CANCEL msg[2], which Content
                              // never reads
};

class CRequestEquipmentPacket : public CServerEquipListPacketBase {
public:
    CRequestEquipmentPacket() : CServerEquipListPacketBase(FLPACKET_CLIENT_REQEQUIPMENT) {}
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CRequestEquipmentPacket>(outPacket);
    }
};

class CRequestCargoPacket : public CServerEquipListPacketBase {
public:
    CRequestCargoPacket() : CServerEquipListPacketBase(FLPACKET_CLIENT_REQCARGO) {}
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CRequestCargoPacket>(outPacket);
    }
};

class CRequestCollisionGroupsPacket : public CDAPacket {
public:
    CRequestCollisionGroupsPacket() : CDAPacket(FLPACKET_CLIENT_REQCOLLISIONGROUPS) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CRequestCollisionGroupsPacket>(outPacket);
    }
    // Modern allocation and value-initialized partial nodes differ from retail's
    // uninitialized two-DWORD node copy, including Pad02; retain this explicit gap.
    std::list<CollisionGroupDesc> Groups;
};

using CRequestShipArchPacket = CScalarPacket<FLPACKET_CLIENT_REQSHIPARCH, unsigned int, false>;
using CRequestHullStatusPacket = CScalarPacket<FLPACKET_CLIENT_REQHULLSTATUS, float>;
using CInterfaceItemUsedPacket = CScalarPacket<FLPACKET_CLIENT_INTERFACEITEMUSED, unsigned int, false>;
class CRequestDifficultyScalePacket : public CScalarPacket<FLPACKET_CLIENT_REQDIFFICULTYSCALE, float, false> {
public:
    CRequestDifficultyScalePacket() { Value = 1.0f; }
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CRequestDifficultyScalePacket>(outPacket);
    }
};

class CRequestRemoveItemPacket : public CDAPacket {
public:
    CRequestRemoveItemPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CRequestRemoveItemPacket>(outPacket);
    }
    unsigned int EquipID;
    int Count;
};

class CRequestUseItemPacket : public CDAPacket {
public:
    CRequestUseItemPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CRequestUseItemPacket>(outPacket);
    }
    unsigned int ObjectID;
    unsigned short ItemID;
    unsigned short Count;
};

class CRequestInvincibilityPacket : public CDAPacket {
public:
    CRequestInvincibilityPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CRequestInvincibilityPacket>(outPacket);
    }
    unsigned int ShipID;
    unsigned char Reason;
    unsigned char Invincible;
};

// Own the exact byte block the native request carries, including a terminator
// only when its producer supplies one. It is not an implicit C++ string codec.
class CItemChangePacketBase : public CDAPacket {
public:
    explicit CItemChangePacketBase(unsigned int packetTypeID);
    ~CItemChangePacketBase() override;
    void CopyHardpoint(const void* data, unsigned int size);
    int Count;
    float Health;
    unsigned char Mounted;
    unsigned int HardpointSize;
    char* Hardpoint;
protected:
    unsigned int EncodeFields(const unsigned int& selector, unsigned char** bufferHolder,
        unsigned int capacity, unsigned int* outLength);
    unsigned int DecodeFields(unsigned int& selector, const unsigned char* buffer,
        unsigned int size, unsigned int* outLength);
};

class CRequestAddItemPacket : public CItemChangePacketBase {
public:
    CRequestAddItemPacket() : CItemChangePacketBase(FLPACKET_CLIENT_REQADDITEM), ArchID(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        return EncodeFields(ArchID, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        return DecodeFields(ArchID, buffer, size, outLength);
    }
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CRequestAddItemPacket>(outPacket);
    }
    unsigned int ArchID;
};

class CRequestModifyItemPacket : public CItemChangePacketBase {
public:
    CRequestModifyItemPacket() : CItemChangePacketBase(FLPACKET_CLIENT_REQMODIFYITEM), EquipID(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        return EncodeFields(EquipID, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override {
        return DecodeFields(EquipID, buffer, size, outLength);
    }
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CRequestModifyItemPacket>(outPacket);
    }
    unsigned int EquipID;
};

using CEnterBasePacket = CScalarPacket<FLPACKET_CLIENT_ENTERBASE, unsigned int, false>;
using CExitBasePacket = CScalarPacket<FLPACKET_CLIENT_EXITBASE, unsigned int, false>;
using CEnterLocationPacket = CScalarPacket<FLPACKET_CLIENT_ENTERLOCATION, unsigned int, false>;
using CExitLocationPacket = CScalarPacket<FLPACKET_CLIENT_EXITLOCATION, unsigned int, false>;
using CSystemSwitchOutCompletePacket = CScalarPacket<FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE, unsigned int, false>;

class CRequestLaunchPacket : public CScalarPacket<FLPACKET_CLIENT_REQUESTLAUNCH, unsigned int, false> {
public:
    void Dump(std::ostream& out) const override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CRequestLaunchPacket>(outPacket);
    }
};

class CClientInfoRequestPacketBase : public CDAPacket {
public:
    explicit CClientInfoRequestPacketBase(unsigned int packetTypeID);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int ID;
    unsigned char Full; // Native wire byte is retained without normalization.
};
template<unsigned int packetTypeID>
class CClientInfoRequestPacket : public CClientInfoRequestPacketBase {
public:
    CClientInfoRequestPacket() : CClientInfoRequestPacketBase(packetTypeID) {}
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CClientInfoRequestPacket>(outPacket);
    }
};
using CRequestBaseInfoPacket = CClientInfoRequestPacket<FLPACKET_CLIENT_REQUESTBASEINFO>;
using CRequestLocationInfoPacket = CClientInfoRequestPacket<FLPACKET_CLIENT_REQUESTLOCATIONINFO>;

using CRequestCharInfoPacket = CEmptyPacket<FLPACKET_CLIENT_REQUESTCHARINFO>;
using CRequestNewCharInfoPacket = CEmptyPacket<FLPACKET_CLIENT_REQUESTNEWCHARINFO>;
using CSkipAutosavePacket = CEmptyPacket<FLPACKET_CLIENT_SKIP_AUTOSAVE>;
using CRequestCreateShipPacket = CEmptyPacket<FLPACKET_CLIENT_REQUESTCREATESHIP>;
using CGFRequestShipInfoPacket = CEmptyPacket<FLPACKET_CLIENT_GFREQUESTSHIPINFO>;

class CDebugCreateShipPacket : public CDAPacket {
public:
    CDebugCreateShipPacket();
    ~CDebugCreateShipPacket() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CDebugCreateShipPacket>(outPacket);
    }

    // TODO: establish the meaning of these native fields. Offsets describe the
    // retail payload; this modern owning representation is never copied to wire.
    unsigned int Field_0x00;
    unsigned int Field_0x04;
    unsigned int Field_0x08;
    unsigned int Field_0x0c;
    unsigned int Field_0x10;
    Vector Field_0x14;
    Vector Field_0x20;
    Quaternion Orientation;
    unsigned int Field_0x3c;
    wchar_t* WideData;
    unsigned int WideCount;
    unsigned char* DataA;
    unsigned int DataSizeA;
    unsigned char* DataB;
    unsigned int DataSizeB;
    unsigned int Field_0x50;
    unsigned int Field_0x54;
    unsigned int Field_0x58;
    unsigned int Field_0x5c;
    unsigned int ArrayCount;
    unsigned int* ArrayData;
};

class CDebugLoadSystemPacket : public CDAPacket {
public:
    CDebugLoadSystemPacket();
    ~CDebugLoadSystemPacket() override;
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CDebugLoadSystemPacket>(outPacket);
    }
    char* Data;
    unsigned int DataSize;
};

class CDebugDestroyObjectPacket : public CDAPacket {
public:
    CDebugDestroyObjectPacket() : CDAPacket(FLPACKET_CLIENT_DBGDESTROYOBJECT) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CDebugDestroyObjectPacket>(outPacket);
    }
    unsigned int Field_0x00; // codec-only: DBGDESTROYOBJECT has no sender in release and its receiver FDUMPs
    unsigned short Field_0x04; // codec-only: DBGDESTROYOBJECT has no sender in release and its receiver FDUMPs
};

class CDebugConsolePacket : public CDAPacket {
public:
    CDebugConsolePacket() : CDAPacket(FLPACKET_CLIENT_DBGCONSOLE), Field_0x00(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CDebugConsolePacket>(outPacket);
    }
    unsigned int Field_0x00; // codec-only: DBGCONSOLE has no sender in release and its receiver FDUMPs
    unsigned char Command[128];
};

class CDebugRelocateShipPacket : public CDAPacket {
public:
    CDebugRelocateShipPacket()
        : CDAPacket(FLPACKET_CLIENT_DBGRELOCATE_SHIP), Position{0.0f, 0.0f, 0.0f} {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CDebugRelocateShipPacket>(outPacket);
    }
    unsigned int Field_0x00; // codec-only: DBGRELOCATE_SHIP has no sender in release and its receiver FDUMPs
    Vector Position;
};

class CDebugFreeSystemPacket : public CDAPacket {
public:
    CDebugFreeSystemPacket() : CDAPacket(FLPACKET_CLIENT_DBGFREESYSTEM) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CDebugFreeSystemPacket>(outPacket);
    }
};

class CCharacterIDPacketBase : public CDAPacket {
public:
    explicit CCharacterIDPacketBase(unsigned int id);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    CharacterID CharID;
};
template<unsigned int id>
class CCharacterIDPacket : public CCharacterIDPacketBase {
public:
    CCharacterIDPacket() : CCharacterIDPacketBase(id) {}
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CCharacterIDPacket>(outPacket);
    }
};
using CSelectCharacterPacket = CCharacterIDPacket<FLPACKET_CLIENT_SELECTCHARACTER>;
using CDestroyCharacterPacket = CCharacterIDPacket<FLPACKET_CLIENT_DESTROYCHAR>;

class CCreateNewCharacterPacket : public CDAPacket {
public:
    CCreateNewCharacterPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CCreateNewCharacterPacket>(outPacket);
    }
    // Retail RC uses 24 wchar_t, RS 64 (the sender's buffer). The decoder copies at most
    // RC's 24; these fields express values, never offsets in a VC6 object representation.
    wchar_t Name[64];
    unsigned int FactionID;
    unsigned int BaseID;
    unsigned int PackageID;
    unsigned int PilotID;
};

class CClientLoginPacket : public CDAPacket {
public:
    CClientLoginPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CClientLoginPacket>(outPacket);
    }
    wchar_t AccountName[256];
    wchar_t Password[256]; // TODO: semantic identity of the second login string.
    unsigned char CreateFlag;
};
