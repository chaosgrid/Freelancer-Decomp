// The 162 packet classes (and their four shared bases), one per packet type. Each class is
// its constructor's stores, its destructor and its Dump; Encode and Decode are CDAPacket's. The member functions the classes declare are defined in PayloadChannel*.cpp,
// Containers.cpp and PacketDump.cpp. Registered by PacketRegistry.cpp.
//
// Retail: rpclocal.dll, the CDAPacket classes.

#pragma once

#include "Transport.h"
#include "Containers.h"
#include "Payloads.h"
#include "Common/CmnMisc.h"
#include "Common/PubTypes.h"

#include <cfloat>
#include <cstddef>
#include <cstdlib>
#include <new>
#include <ostream>

// The base of the five classes that carry one equipment handle pointer.
class CRPCEquipListPacket : public CDAPacket {
protected:
    explicit CRPCEquipListPacket(unsigned int inPacketID) : CDAPacket(inPacketID) {}
public:
    ~CRPCEquipListPacket() override {
        RPCEquipWireHandle* handle = EquipHandle;
        if (handle != nullptr) {
            handle->Destroy();
            ::operator delete(handle);
        }
    }
    // Allocates the handle when there is none (operator new, result untested), then
    // deep-copies source into it (Containers.cpp).
    void AssignEquipHandle(const RPCEquipWireHandle* source);
    // The inverse, a deep copy into dest; no handle, no copy.
    void ExtractEquipHandle(RPCEquipWireHandle* dest) const;

    // The heap-allocated handle the list hangs off.
    RPCEquipWireHandle* EquipHandle;
};

// The abstract base of CServerCreateShipPacket and CServerCreateSolarPacket. The
// create-object header the original builds and tears down in this class is held as the
// first member of each derived payload, RPCCreateObjectWire (Containers.h); that type's
// constructor and destructor do this class's work: the head stores, the Common.dll list and
// DamageList constructors, and on the way out the DamageList, the list, the handle and the
// id block. Destruction order: derived body, then the payload member (header last), then
// CDAPacket.
class CRPCCreateObjectPacket : public CDAPacket {
protected:
    explicit CRPCCreateObjectPacket(unsigned int inPacketID) : CDAPacket(inPacketID) {}
public:
    ~CRPCCreateObjectPacket() override = 0;
};

// Empty: the members the original destroys here belong to RPCCreateObjectWire and are gone
// by the time this body runs.
inline CRPCCreateObjectPacket::~CRPCCreateObjectPacket() {
}

// The base of the two collision-group classes, CServerSetCollisionGroupsPacket and
// CClientRequestCollisionGroupsPacket; it holds their shared destructor. The derived
// constructors build the list.
class CRPCCollisionGroupPacket : public CDAPacket {
protected:
    explicit CRPCCollisionGroupPacket(unsigned int inPacketID) : CDAPacket(inPacketID) {}
public:
    ~CRPCCollisionGroupPacket() override {
        RPCPacketDestroyEmbeddedList(&Wire);
    }
    // Assigns source to the payload list (std::list::operator=). Called by the two senders,
    // SendServerSetCollisionGroups and IServerImpl::ReqCollisionGroups. Defined in
    // Containers.cpp.
    void AssignGroups(const std::list<CollisionGroupDesc>& source);
    // The std::list header itself.
    RPCCollisionGroupList Wire;
};

// The base of the two classes that carry a CharacterID, CClientSelectCharacterPacket and
// CClientDestroyCharacterPacket; it holds their shared Dump.
class CRPCCharacterIDPacket : public CDAPacket {
protected:
    explicit CRPCCharacterIDPacket(unsigned int inPacketID) : CDAPacket(inPacketID) {}
public:
    void Dump(std::ostream& out) const override;
    // A CharacterID image (its Buffer); held as raw bytes because CharacterID's own
    // constructor zeroes all 0x200 bytes, while the packet constructors store only the
    // first.
    char CharacterID[0x200];
};

// ===========================================================================
// Channel 1 -- the classes registered by RPCRegisterCommonPackets, in its registration order.
// ===========================================================================

// FLPACKET_COMMON_FIREWEAPON -- id 0x10002.
class CCommonFireWeaponPacket : public CDAPacket {
public:
    CCommonFireWeaponPacket() : CDAPacket(FLPACKET_COMMON_FIREWEAPON) {
        Wire.ObjectID = 0;
        Wire.TargetPos = {FLT_MAX, FLT_MAX, FLT_MAX};
        // The original copies an uninitialised stack byte here; here it starts at zero.
        Wire.Hardpoints.AllocPad = 0;
        Wire.Hardpoints.Begin = nullptr;
        Wire.Hardpoints.End = nullptr;
        Wire.Hardpoints.Cap = nullptr;
    }
    ~CCommonFireWeaponPacket() override {
        // No test: free, then the three dwords of the hardpoint vector cleared.
        ::operator delete(Wire.Hardpoints.Begin);
        Wire.Hardpoints.Begin = nullptr;
        Wire.Hardpoints.End = nullptr;
        Wire.Hardpoints.Cap = nullptr;
    }
    PayloadCommonFireWeapon Wire;
};

// FLPACKET_COMMON_UPDATEOBJECT -- id 0x10001.
class CCommonUpdateObjectPacket : public CDAPacket {
public:
    CCommonUpdateObjectPacket() : CDAPacket(FLPACKET_COMMON_UPDATEOBJECT) {
        Wire.Position = {0.0f, 0.0f, 0.0f};
        Wire.Orientation.w = 1.0f;
        Wire.Orientation.x = 0.0f;
        Wire.Orientation.y = 0.0f;
        Wire.Orientation.z = 0.0f;
    }
    PayloadCommonUpdateObject Wire;
};

// FLPACKET_COMMON_CHATMSG -- id 0x10005.
class CCommonChatMsgPacket : public CDAPacket {
public:
    CCommonChatMsgPacket() : CDAPacket(FLPACKET_COMMON_CHATMSG) {
        Wire.Buffer = nullptr;
        Wire.Size = 0;
        Wire.SenderID = 0;
        Wire.TargetID = 0;
    }
    ~CCommonChatMsgPacket() override {
        if (Wire.Buffer != nullptr) {
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadCommonChatMsg Wire;
};

// FLPACKET_COMMON_ACTIVATEEQUIP -- id 0x10008.
class CCommonActivateEquipPacket : public CDAPacket {
public:
    CCommonActivateEquipPacket() : CDAPacket(FLPACKET_COMMON_ACTIVATEEQUIP) {
        Wire.EquipID = 0;
    }
    PayloadCommonActivateEquip Wire;
};

// FLPACKET_COMMON_SETTARGET -- id 0x10004.
class CCommonSetTargetPacket : public CDAPacket {
public:
    CCommonSetTargetPacket() : CDAPacket(FLPACKET_COMMON_SETTARGET) {
        Wire.SubObjID = 0;
        Wire.TargetSubObjID = 0;
    }
    PayloadCommonSetTarget Wire;
};

// FLPACKET_COMMON_ACTIVATECRUISE -- id 0x1000e.
class CCommonActivateCruisePacket : public CDAPacket {
public:
    CCommonActivateCruisePacket() : CDAPacket(FLPACKET_COMMON_ACTIVATECRUISE) {
    }
    PayloadCommonActivateCruise Wire;
};

// FLPACKET_COMMON_ACTIVATETHRUSTERS -- id 0x10015.
class CCommonActivateThrustersPacket : public CDAPacket {
public:
    CCommonActivateThrustersPacket() : CDAPacket(FLPACKET_COMMON_ACTIVATETHRUSTERS) {
    }
    PayloadCommonActivateThrusters Wire;
};

// FLPACKET_COMMON_GOTRADELANE -- id 0x1000f.
class CCommonGoTradeLanePacket : public CDAPacket {
public:
    CCommonGoTradeLanePacket() : CDAPacket(FLPACKET_COMMON_GOTRADELANE) {
    }
    PayloadCommonGoTradelane Wire;
};

// FLPACKET_COMMON_STOPTRADELANE -- id 0x10010.
class CCommonStopTradeLanePacket : public CDAPacket {
public:
    CCommonStopTradeLanePacket() : CDAPacket(FLPACKET_COMMON_STOPTRADELANE) {
        Wire.ShipID = 0;
        Wire.TradelaneRing1 = 0;
        Wire.TradelaneRing2 = 0;
    }
    PayloadCommonStopTradelane Wire;
};

// FLPACKET_COMMON_SET_WEAPON_GROUP -- id 0x10011.
class CCommonSetWeaponGroupPacket : public CDAPacket {
public:
    CCommonSetWeaponGroupPacket() : CDAPacket(FLPACKET_COMMON_SET_WEAPON_GROUP) {
        Wire.Buffer = nullptr;
        Wire.OwnsBuffer = 0;
    }
    ~CCommonSetWeaponGroupPacket() override {
        // OwnsBuffer says whether the packet owns Buffer. Both local senders of this packet
        // store the caller's pointer and leave it zero; the wire decoder sets it on its own
        // allocation.
        if (Wire.OwnsBuffer != 0 &&
            Wire.Buffer != nullptr) {
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadCommonBuffer Wire;
};

// FLPACKET_COMMON_PLAYER_TRADE -- id 0x10012.
class CCommonPlayerTradePacket : public CDAPacket {
public:
    CCommonPlayerTradePacket() : CDAPacket(FLPACKET_COMMON_PLAYER_TRADE) {
        Wire.SubType = 0;
        Wire.Reason = 0;
        Wire.ShipID = 0;
        Wire.EquipArchID = 0xffffffff;
        Wire.EquipCount = 0;
        Wire.EquipStatus = 0.0f;
        Wire.Money = 0;
        Wire.Accepted = 0;
    }
    PayloadCommonPlayerTrade Wire;
};

// FLPACKET_COMMON_SET_VISITED_STATE -- id 0x10013.
class CCommonSetVisitedStatePacket : public CDAPacket {
public:
    CCommonSetVisitedStatePacket() : CDAPacket(FLPACKET_COMMON_SET_VISITED_STATE) {
        Wire.Buffer = nullptr;
        Wire.OwnsBuffer = 0;
    }
    ~CCommonSetVisitedStatePacket() override {
        // The owns-the-block flag, as in CCommonSetWeaponGroupPacket.
        if (Wire.OwnsBuffer != 0 &&
            Wire.Buffer != nullptr) {
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadCommonBuffer Wire;
};

// FLPACKET_COMMON_JETTISONCARGO -- id 0x10014.
class CCommonJettisonCargoPacket : public CDAPacket {
public:
    CCommonJettisonCargoPacket() : CDAPacket(FLPACKET_COMMON_JETTISONCARGO) {
        Wire.ObjectID = 0;
        Wire.ItemID = 0;
        Wire.Count = 0;
    }
    PayloadCommonJettisonCargo Wire;
};

// FLPACKET_COMMON_REQUEST_BEST_PATH -- id 0x10016.
class CCommonRequestBestPathPacket : public CDAPacket {
public:
    CCommonRequestBestPathPacket() : CDAPacket(FLPACKET_COMMON_REQUEST_BEST_PATH) {
        Wire.Buffer = nullptr;
        Wire.OwnsBuffer = 0;
    }
    ~CCommonRequestBestPathPacket() override {
        // The owns-the-block flag, as in CCommonSetWeaponGroupPacket.
        if (Wire.OwnsBuffer != 0 &&
            Wire.Buffer != nullptr) {
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadCommonBuffer Wire;
};

// FLPACKET_COMMON_REQUEST_PLAYER_STATS -- id 0x10018.
class CCommonRequestPlayerStatsPacket : public CDAPacket {
public:
    CCommonRequestPlayerStatsPacket() : CDAPacket(FLPACKET_COMMON_REQUEST_PLAYER_STATS) {
        Wire.Buffer = nullptr;
        Wire.OwnsBuffer = 0;
    }
    ~CCommonRequestPlayerStatsPacket() override {
        // The owns-the-block flag, as in CCommonSetWeaponGroupPacket.
        if (Wire.OwnsBuffer != 0 &&
            Wire.Buffer != nullptr) {
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadCommonBuffer Wire;
};

// FLPACKET_COMMON_POP_UP_DIALOG -- id 0x1001b.
class CCommonPopUpDialogPacket : public CDAPacket {
public:
    CCommonPopUpDialogPacket() : CDAPacket(FLPACKET_COMMON_POP_UP_DIALOG) {
        Wire.TitleSize = 0;
        Wire.TitleData = nullptr;
        Wire.TextSize = 0;
        Wire.TextData = nullptr;
        Wire.Buttons = 0;
    }
    ~CCommonPopUpDialogPacket() override {
        // TextData is freed before TitleData, as in the original.
        if (Wire.TextData != nullptr) {
            ::operator delete(Wire.TextData);
        }
        if (Wire.TitleData != nullptr) {
            ::operator delete(Wire.TitleData);
        }
    }
    PayloadCommonPopUpDialog Wire;
};

// FLPACKET_COMMON_REQUEST_GROUP_POSITIONS -- id 0x10017.
class CCommonRequestGroupPositionsPacket : public CDAPacket {
public:
    CCommonRequestGroupPositionsPacket() : CDAPacket(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS) {
        Wire.Buffer = nullptr;
        Wire.OwnsBuffer = 0;
    }
    ~CCommonRequestGroupPositionsPacket() override {
        // The owns-the-block flag, as in CCommonSetWeaponGroupPacket.
        if (Wire.OwnsBuffer != 0 &&
            Wire.Buffer != nullptr) {
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadCommonBuffer Wire;
};

// FLPACKET_COMMON_SET_MISSION_LOG -- id 0x10019.
class CCommonSetMissionLogPacket : public CDAPacket {
public:
    CCommonSetMissionLogPacket() : CDAPacket(FLPACKET_COMMON_SET_MISSION_LOG) {
        Wire.Buffer = nullptr;
        Wire.OwnsBuffer = 0;
    }
    ~CCommonSetMissionLogPacket() override {
        // The owns-the-block flag, as in CCommonSetWeaponGroupPacket.
        if (Wire.OwnsBuffer != 0 &&
            Wire.Buffer != nullptr) {
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadCommonBuffer Wire;
};

// FLPACKET_COMMON_REQUEST_RANK_LEVEL -- id 0x1001a.
class CCommonRequestRankLevelPacket : public CDAPacket {
public:
    CCommonRequestRankLevelPacket() : CDAPacket(FLPACKET_COMMON_REQUEST_RANK_LEVEL) {
        Wire.Buffer = nullptr;
        Wire.OwnsBuffer = 0;
    }
    ~CCommonRequestRankLevelPacket() override {
        // The owns-the-block flag, as in CCommonSetWeaponGroupPacket.
        if (Wire.OwnsBuffer != 0 &&
            Wire.Buffer != nullptr) {
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadCommonBuffer Wire;
};

// FLPACKET_COMMON_SET_INTERFACE_STATE -- id 0x1001c.
class CCommonSetInterfaceStatePacket : public CDAPacket {
public:
    CCommonSetInterfaceStatePacket() : CDAPacket(FLPACKET_COMMON_SET_INTERFACE_STATE) {
        Wire.Buffer = nullptr;
        Wire.OwnsBuffer = 0;
    }
    ~CCommonSetInterfaceStatePacket() override {
        // The owns-the-block flag, as in CCommonSetWeaponGroupPacket.
        if (Wire.OwnsBuffer != 0 &&
            Wire.Buffer != nullptr) {
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadCommonBuffer Wire;
};

// FLPACKET_COMMON_TRACTOROBJECTS -- id 0x1001d.
class CCommonTractorObjectsPacket : public CDAPacket {
public:
    CCommonTractorObjectsPacket() : CDAPacket(FLPACKET_COMMON_TRACTOROBJECTS) {
        Wire.ObjectID = 0;
        Wire.TractorEquipID = 0;
        // The original copies an uninitialised stack byte here; here it starts at zero.
        Wire.TargetIDs.AllocPad = 0;
        Wire.TargetIDs.Begin = nullptr;
        Wire.TargetIDs.End = nullptr;
        Wire.TargetIDs.Cap = nullptr;
    }
    ~CCommonTractorObjectsPacket() override {
        // No test: free, then the three vector dwords cleared.
        ::operator delete(Wire.TargetIDs.Begin);
        Wire.TargetIDs.Begin = nullptr;
        Wire.TargetIDs.End = nullptr;
        Wire.TargetIDs.Cap = nullptr;
    }
    PayloadCommonTractorObjects Wire;
};

// ===========================================================================
// Channel 2 -- the classes registered by RPCRegisterServerPackets, in its registration order.
// ===========================================================================

// FLPACKET_SERVER_CONNECTRESPONSE -- id 0x20001.
class CServerConnectResponsePacket : public CDAPacket {
public:
    CServerConnectResponsePacket() : CDAPacket(FLPACKET_SERVER_CONNECTRESPONSE) {
        Wire.ClientID = 0;
    }
    void Dump(std::ostream& out) const override;
    PayloadServerConnectResponse Wire;
};

// FLPACKET_SERVER_LOGINRESPONSE -- id 0x20002.
class CServerLoginResponsePacket : public CDAPacket {
public:
    CServerLoginResponsePacket() : CDAPacket(FLPACKET_SERVER_LOGINRESPONSE) {
        Wire.Field_0x00 = 0;
    }
    void Dump(std::ostream& out) const override;
    PayloadServerByte Wire;
};

// FLPACKET_SERVER_DAMAGEOBJECT -- id 0x20005.
class CDAPDamageSpaceObj : public CDAPacket {
public:
    CDAPDamageSpaceObj() : CDAPacket(FLPACKET_SERVER_DAMAGEOBJECT) {
    }
    ~CDAPDamageSpaceObj() override {
        // The payload holds Common.dll's DamageList itself, whose destructor runs after this
        // body.
    }
    // The constructor leaves the object id unset, as in the original.
    PayloadServerDamageObject Wire;
};

// FLPACKET_SERVER_DESTROYOBJECT -- id 0x20006.
class CServerDestroyObjectPacket : public CDAPacket {
public:
    CServerDestroyObjectPacket() : CDAPacket(FLPACKET_SERVER_DESTROYOBJECT) {
        Wire.ObjectID = 0;
        Wire.DestroyType = 0;
    }
    PayloadServerDestroyObject Wire;
};

// FLPACKET_SERVER_CREATESHIP -- id 0x20004.
class CServerCreateShipPacket : public CRPCCreateObjectPacket {
public:
    // Wire.Header is built first, by RPCCreateObjectWire's constructors
    // (the head, then COMMON.DLL's std::list<CollisionGroupDesc> ctor at +0x74 and
    // DamageList ctor at +0x80); the body is the tail. The offsets here and in the destructor
    // are retail's (header 0x7c). The port's RPCCreateObjectWire is 0x80 bytes (this build's
    // std::list and DamageList, Containers.h), so every tail field sits 4 bytes later.
    CServerCreateShipPacket() : CRPCCreateObjectPacket(FLPACKET_SERVER_CREATESHIP) {
        Wire.UsingTradelane = 0;         // byte +0x9c
        Wire.VelXBits = 0;                // +0xa0
        Wire.VelY = 0.0f;                 // +0xa4 (integer 0 == +0.0f)
        Wire.VelZ = 0.0f;                 // +0xa8
        Wire.AngVelXBits = 0;             // +0xac
        Wire.AngVelY = 0.0f;              // +0xb0
        Wire.AngVelZ = 0.0f;              // +0xb4
        Wire.Throttle = 0.0f;             // +0xb8
        Wire.OwnerPlayer = 0;             // +0xbc
        Wire.GroupNameID = 0;             // word +0xc0
        Wire.ReputationRank = 0;          // byte +0xc2
        Wire.GroupID = 0;                 // word +0xc4
        Wire.NameASize = 0;               // +0xc8
        Wire.NameABuffer = nullptr;       // +0xcc
        Wire.NameBSize = 0;               // +0xd0
        Wire.NameBBuffer = nullptr;       // +0xd4
        Wire.DisplayNameLength = 0;       // +0xd8
        Wire.DisplayName = nullptr;       // +0xdc
        Wire.Affiliation = 0;             // +0xe0
        Wire.Attitude = 0.0f;             // +0xe4
        Wire.MarkedBy = 0;               // byte +0xe8
    }
    ~CServerCreateShipPacket() override {
        if (Wire.DisplayName != nullptr) {
            ::operator delete(Wire.DisplayName);
            Wire.DisplayName = nullptr;
        }
        if (Wire.NameBBuffer != nullptr) {
            ::operator delete(Wire.NameBBuffer);
        }
        if (Wire.NameABuffer != nullptr) {
            ::operator delete(Wire.NameABuffer);
        }
        // Wire.Header's destructor and ~CDAPacket follow.
    }
    PayloadServerCreateShip Wire;   // +0x20
};
static_assert(sizeof(CServerCreateShipPacket) == 0x20 + sizeof(PayloadServerCreateShip),
              "FLPACKET_SERVER_CREATESHIP: the payload member starts at +0x20");

// FLPACKET_SERVER_REQUEST_RETURNED -- id 0x20044.
class CServerRequestReturnedPacket : public CDAPacket {
public:
    CServerRequestReturnedPacket() : CDAPacket(FLPACKET_SERVER_REQUEST_RETURNED) {
    }
    PayloadServerRequestReturned Wire;
};

// FLPACKET_SERVER_CHARACTERINFO -- id 0x20003.
class CDAPCharacterInfo : public CDAPacket {
public:
    CDAPCharacterInfo() : CDAPacket(FLPACKET_SERVER_CHARACTERINFO) {
        RPCPacketBuildListSentinel(&Wire.Records, sizeof(RPCCharacterInfoWireNode));
    }
    ~CDAPCharacterInfo() override {
        // Every record first (two id blocks, the collision list, the equipment handle, the
        // two strings, the record), then the nodes and the sentinel.
        Wire.Records.Release();
    }
    void Dump(std::ostream& out) const override;
    PayloadServerCharacterInfo Wire;
};

// FLPACKET_SERVER_LAUNCH -- id 0x20007.
class CServerLaunchPacket : public CDAPacket {
public:
    CServerLaunchPacket() : CDAPacket(FLPACKET_SERVER_LAUNCH) {
        Wire.Position = {0.0f, 0.0f, 0.0f};
        Wire.Orientation.w = 1.0f;
        Wire.Orientation.x = 0.0f;
        Wire.Orientation.y = 0.0f;
        Wire.Orientation.z = 0.0f;
    }
    void Dump(std::ostream& out) const override;
    PayloadServerLaunch Wire;
};

// FLPACKET_SERVER_CHARSELECTVERIFIED -- id 0x20008.
class CServerCharSelectVerifiedPacket : public CDAPacket {
public:
    CServerCharSelectVerifiedPacket() : CDAPacket(FLPACKET_SERVER_CHARSELECTVERIFIED) {
    }
    void Dump(std::ostream& out) const override;
    PayloadServerCharSelectVerified Wire;
};

// FLPACKET_SERVER_ACTIVATEOBJECT -- id 0x2000a.
class CServerActivateObjectPacket : public CDAPacket {
public:
    CServerActivateObjectPacket() : CDAPacket(FLPACKET_SERVER_ACTIVATEOBJECT) {
    }
    PayloadServerActivateObject Wire;
};

// FLPACKET_SERVER_LAND -- id 0x2000b.
class CServerLandPacket : public CDAPacket {
public:
    CServerLandPacket() : CDAPacket(FLPACKET_SERVER_LAND) {
    }
    ServerLandInfo Wire;
};

// FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST -- id 0x2000e.
class CServerGFCompleteNewsBroadcastListPacket : public CDAPacket {
public:
    CServerGFCompleteNewsBroadcastListPacket() : CDAPacket(FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST) {
    }
    PayloadServerDword Wire;
};

// FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST -- id 0x20010.
class CServerGFCompleteMissionComputerListPacket : public CDAPacket {
public:
    CServerGFCompleteMissionComputerListPacket() : CDAPacket(FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST) {
    }
    PayloadServerDword Wire;
};

// FLPACKET_SERVER_GFCOMPLETECHARLIST -- id 0x2000f.
class CServerGFCompleteCharListPacket : public CDAPacket {
public:
    CServerGFCompleteCharListPacket() : CDAPacket(FLPACKET_SERVER_GFCOMPLETECHARLIST) {
    }
    PayloadServerDword Wire;
};

// FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST -- id 0x20011.
class CServerGFCompleteScriptBehaviorListPacket : public CDAPacket {
public:
    CServerGFCompleteScriptBehaviorListPacket() : CDAPacket(FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST) {
    }
    PayloadServerDword Wire;
};

// FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST -- id 0x20013.
class CServerGFCompleteAmbientScriptListPacket : public CDAPacket {
public:
    CServerGFCompleteAmbientScriptListPacket() : CDAPacket(FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST) {
    }
    PayloadServerDword Wire;
};

// FLPACKET_SERVER_SYSTEM_SWITCH_OUT -- id 0x20021.
class CServerSystemSwitchOutPacket : public CDAPacket {
public:
    CServerSystemSwitchOutPacket() : CDAPacket(FLPACKET_SERVER_SYSTEM_SWITCH_OUT) {
    }
    ServerSystemSwitchOutInfo Wire;
};

// FLPACKET_SERVER_SYSTEM_SWITCH_IN -- id 0x20022.
class CServerSystemSwitchInPacket : public CDAPacket {
public:
    CServerSystemSwitchInPacket() : CDAPacket(FLPACKET_SERVER_SYSTEM_SWITCH_IN) {
        Wire.Position = {0.0f, 0.0f, 0.0f};
        Wire.Orientation.w = 1.0f;
        Wire.Orientation.x = 0.0f;
        Wire.Orientation.y = 0.0f;
        Wire.Orientation.z = 0.0f;
    }
    PayloadServerSystemSwitchIn Wire;
};

// FLPACKET_SERVER_SETSHIPARCH -- id 0x20023.
class CServerSetShipArchPacket : public CDAPacket {
public:
    CServerSetShipArchPacket() : CDAPacket(FLPACKET_SERVER_SETSHIPARCH) {
        Wire.Field_0x00 = 0;
    }
    PayloadServerDword Wire;
};

// FLPACKET_SERVER_SETEQUIPMENT -- id 0x20024.
class CServerSetEquipmentPacket : public CRPCEquipListPacket {
public:
    CServerSetEquipmentPacket() : CRPCEquipListPacket(FLPACKET_SERVER_SETEQUIPMENT) {
        EquipHandle = nullptr;
    }
    ~CServerSetEquipmentPacket() override {
        // ~CRPCEquipListPacket frees the handle.
    }
};

// FLPACKET_SERVER_SETCARGO -- id 0x20025.
class CServerSetCargoPacket : public CRPCEquipListPacket {
public:
    CServerSetCargoPacket() : CRPCEquipListPacket(FLPACKET_SERVER_SETCARGO) {
        EquipHandle = nullptr;
    }
    ~CServerSetCargoPacket() override {
        // ~CRPCEquipListPacket frees the handle.
    }
};

// FLPACKET_SERVER_REQUESTCREATESHIPRESP -- id 0x20027.
class CServerRequestCreateShipRespPacket : public CDAPacket {
public:
    CServerRequestCreateShipRespPacket() : CDAPacket(FLPACKET_SERVER_REQUESTCREATESHIPRESP) {
    }
    PayloadServerRequestCreateShipResp Wire;
};

// FLPACKET_SERVER_SETSTARTROOM -- id 0x2000d.
class CServerSetStartRoomPacket : public CDAPacket {
public:
    CServerSetStartRoomPacket() : CDAPacket(FLPACKET_SERVER_SETSTARTROOM) {
    }
    PayloadServerDwordPair Wire;
};

// FLPACKET_SERVER_GFDESTROYCHARACTER -- id 0x20015.
class CServerGFDestroyCharacterPacket : public CDAPacket {
public:
    CServerGFDestroyCharacterPacket() : CDAPacket(FLPACKET_SERVER_GFDESTROYCHARACTER) {
    }
    PayloadServerDwordPair Wire;
};

// FLPACKET_SERVER_GFDESTROYNEWSBROADCAST -- id 0x20014.
class CServerGFDestroyNewsBroadcastPacket : public CDAPacket {
public:
    CServerGFDestroyNewsBroadcastPacket() : CDAPacket(FLPACKET_SERVER_GFDESTROYNEWSBROADCAST) {
    }
    PayloadServerDwordPair Wire;
};

// FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER -- id 0x20016.
class CServerGFDestroyMissionComputerPacket : public CDAPacket {
public:
    CServerGFDestroyMissionComputerPacket() : CDAPacket(FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER) {
    }
    PayloadServerDwordPair Wire;
};

// FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR -- id 0x20017.
class CServerGFDestroyScriptBehaviorPacket : public CDAPacket {
public:
    CServerGFDestroyScriptBehaviorPacket() : CDAPacket(FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR) {
    }
    PayloadServerDwordPair Wire;
};

// FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT -- id 0x20019.
class CServerGFDestroyAmbientScriptPacket : public CDAPacket {
public:
    CServerGFDestroyAmbientScriptPacket() : CDAPacket(FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT) {
    }
    PayloadServerDwordPair Wire;
};

// FLPACKET_SERVER_GFSCRIPTBEHAVIOR -- id 0x2001a.
class CServerGFScriptBehaviorPacket : public CDAPacket {
public:
    CServerGFScriptBehaviorPacket() : CDAPacket(FLPACKET_SERVER_GFSCRIPTBEHAVIOR) {
        Wire.Size = 0;
        Wire.Buffer = nullptr;
    }
    ~CServerGFScriptBehaviorPacket() override {
        if (Wire.Buffer != nullptr) {
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadServerBlob Wire;
};

// FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT -- id 0x2001f.
class CServerGFUpdateAmbientScriptPacket : public CDAPacket {
public:
    CServerGFUpdateAmbientScriptPacket() : CDAPacket(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT) {
        Wire.Buffer = nullptr;
        Wire.Size = 0;
    }
    ~CServerGFUpdateAmbientScriptPacket() override {
        if (Wire.Buffer != nullptr) {
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadServerBlobReversed Wire;
};

// FLPACKET_SERVER_MISSIONSAVEA -- id 0x2005b.
class CServerMissionSaveAPacket : public CDAPacket {
public:
    CServerMissionSaveAPacket() : CDAPacket(FLPACKET_SERVER_MISSIONSAVEA) {
    }
    PayloadServerDword Wire;
};

// FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER -- id 0x2001d.
class CServerGFUpdateMissionComputerPacket : public CDAPacket {
public:
    CServerGFUpdateMissionComputerPacket() : CDAPacket(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER) {
        Wire.Size = 0;
        Wire.Buffer = nullptr;
    }
    ~CServerGFUpdateMissionComputerPacket() override {
        if (Wire.Buffer != nullptr) {
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadServerBlob Wire;
};

// FLPACKET_SERVER_GFUPDATENEWSBROADCAST -- id 0x2001e.
class CServerGFUpdateNewsBroadcastPacket : public CDAPacket {
public:
    CServerGFUpdateNewsBroadcastPacket() : CDAPacket(FLPACKET_SERVER_GFUPDATENEWSBROADCAST) {
        Wire.Size = 0;
        Wire.Buffer = nullptr;
    }
    ~CServerGFUpdateNewsBroadcastPacket() override {
        if (Wire.Buffer != nullptr) {
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadServerBlob Wire;
};

// FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE -- id 0x20020.
class CServerGFMissionVendorAcceptancePacket : public CDAPacket {
public:
    CServerGFMissionVendorAcceptancePacket() : CDAPacket(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE) {
        Wire.Size = 0;
        Wire.Buffer = nullptr;
    }
    ~CServerGFMissionVendorAcceptancePacket() override {
        if (Wire.Buffer != nullptr) {
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadServerBlob Wire;
};

// FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY -- id 0x2005a.
class CServerGFMissionVendorWhyEmptyPacket : public CDAPacket {
public:
    CServerGFMissionVendorWhyEmptyPacket() : CDAPacket(FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY) {
    }
    PayloadServerByte Wire;
};

// FLPACKET_SERVER_GFUPDATECHAR -- id 0x20026.
class CServerGFUpdateCharPacket : public CDAPacket {
public:
    CServerGFUpdateCharPacket() : CDAPacket(FLPACKET_SERVER_GFUPDATECHAR) {
        Wire.Size = 0;
        Wire.Buffer = nullptr;
    }
    ~CServerGFUpdateCharPacket() override {
        if (Wire.Buffer != nullptr) {
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadServerBlob Wire;
};

// FLPACKET_SERVER_CREATELOOT -- id 0x20028.
class CServerCreateLootPacket : public CDAPacket {
public:
    CServerCreateLootPacket() : CDAPacket(FLPACKET_SERVER_CREATELOOT) {
        Wire.OwnerID = 0;
        Wire.Kind = 0;
        RPCPacketBuildListSentinel(&Wire.Items, sizeof(RPCLootWireNode));
    }
    ~CServerCreateLootPacket() override {
        RPCPacketDestroyEmbeddedList(&Wire.Items);
    }

    // The Wire.Items list; bodies in Containers.cpp.
    // The constructor's share, for a list not built yet: dummy node pointing at itself,
    // size 0.
    void InitLootList();
    // Appends one node at the tail holding a copy of record, then increments the size.
    void PushBackLoot(const RPCLootWireRecord& record);
    PayloadServerCreateLoot Wire;
};

// FLPACKET_SERVER_SETREPUTATION -- id 0x20029.
class CServerSetReputationPacket : public CDAPacket {
public:
    CServerSetReputationPacket() : CDAPacket(FLPACKET_SERVER_SETREPUTATION) {
        Wire.NameASize = 0;
        Wire.NameABuffer = nullptr;
        Wire.NameBSize = 0;
        Wire.NameBBuffer = nullptr;
        Wire.MaskNames = SET_REPUTATION_MASK_NAMES;
        Wire.Attitude = 0.0f;
        Wire.MaskAffiliation = SET_REPUTATION_MASK_AFFILIATION;
        Wire.MaskDisplayName = SET_REPUTATION_MASK_DISPLAY_NAME;
        Wire.MaskRelationsByte = SET_REPUTATION_MASK_RELATIONS_BYTE;
        Wire.MaskRelationsWord = SET_REPUTATION_MASK_RELATIONS_WORD;
        RPCPacketBuildListSentinel(&Wire.Relations, sizeof(RPCRelationNode));
        Wire.Flags = 0;
        Wire.VibeHandle = 0;
        Wire.DisplayNameLength = 0;
        Wire.DisplayName = nullptr;
        Wire.Affiliation = NO_AFFILIATION;
    }
    ~CServerSetReputationPacket() override {
        // Frees every node's value first, testing each for null.
        RPCRelationNode* sentinel = Wire.Relations.Head;
        for (RPCRelationNode* node = sentinel->Next; node != sentinel; node = node->Next) {
            if (node->Value != nullptr) {
                ::operator delete(node->Value);
            }
        }
        if (Wire.DisplayName != nullptr) {
            ::operator delete(Wire.DisplayName);
        }
        RPCPacketDestroyEmbeddedList(&Wire.Relations);
        if (Wire.NameBBuffer != nullptr) {
            ::operator delete(Wire.NameBBuffer);
        }
        if (Wire.NameABuffer != nullptr) {
            ::operator delete(Wire.NameABuffer);
        }
    }
    void Dump(std::ostream& out) const override;
    PayloadServerSetReputation Wire;
};

// FLPACKET_SERVER_ADJUSTATTITUDE -- id 0x2002a.
class CServerAdjustAttitudePacket : public CDAPacket {
public:
    CServerAdjustAttitudePacket() : CDAPacket(FLPACKET_SERVER_ADJUSTATTITUDE) {
    }
    PayloadServerAdjustAttitude Wire;   // +0x20
};
static_assert(sizeof(CServerAdjustAttitudePacket) == 0x28, "FLPACKET_SERVER_ADJUSTATTITUDE is operator new(0x28)");
static_assert(offsetof(CServerAdjustAttitudePacket, Wire) == 0x20, "SERVER_ADJUSTATTITUDE: payload at +0x20");

// FLPACKET_SERVER_SETGROUPFEELINGS -- id 0x2002b.
class CServerSetGroupFeelingsPacket : public CDAPacket {
public:
    CServerSetGroupFeelingsPacket() : CDAPacket(FLPACKET_SERVER_SETGROUPFEELINGS) {
        Wire.Name = nullptr;
        Wire.NameSize = 0;
        RPCPacketBuildListSentinel(&Wire.Relations, sizeof(RPCRelationNode));
    }
    ~CServerSetGroupFeelingsPacket() override {
        // Frees every node's value first, testing each for null.
        RPCRelationNode* sentinel = Wire.Relations.Head;
        for (RPCRelationNode* node = sentinel->Next; node != sentinel; node = node->Next) {
            if (node->Value != nullptr) {
                ::operator delete(node->Value);
            }
        }
        if (Wire.Name != nullptr) {
            ::operator delete(Wire.Name);
        }
        RPCPacketDestroyEmbeddedList(&Wire.Relations);
    }
    PayloadServerSetGroupFeelings Wire;
};

// FLPACKET_SERVER_CREATEMINE -- id 0x2002c.
class CServerCreateMinePacket : public CDAPacket {
public:
    CServerCreateMinePacket() : CDAPacket(FLPACKET_SERVER_CREATEMINE) {
        Wire.ObjID = 0;
        Wire.ArchetypeNickname = 0;
        Wire.OwnerID = 0;
        Wire.SubObjID = 0;
        Wire.OrientWBits = 0x3f800000;         // 1.0f
        Wire.OrientXBits = 0;
        Wire.OrientYBits = 0;
        Wire.OrientZBits = 0;
        Wire.PosXBits = 0;
        Wire.PosYBits = 0;
        Wire.PosZBits = 0;
        Wire.VelXBits = 0;
        Wire.VelYBits = 0;
        Wire.VelZBits = 0;
        Wire.AngVelXBits = 0;
        Wire.AngVelYBits = 0;
        Wire.AngVelZBits = 0;
        Wire.OwnerPlayer = 0;
    }
    PayloadServerCreateMine Wire;
};

// FLPACKET_SERVER_CREATECOUNTER -- id 0x2002d.
class CServerCreateCounterPacket : public CDAPacket {
public:
    CServerCreateCounterPacket() : CDAPacket(FLPACKET_SERVER_CREATECOUNTER) {
        Wire.ArchetypeNickname = 0;
        Wire.ObjID = 0;
        Wire.OwnerPlayer = 0;
        Wire.OwnerID = 0;
        Wire.SubObjID = SUBOBJ_ID_NONE;
        Wire.OrientWBits = 0x3f800000;         // 1.0f
        Wire.OrientXBits = 0;
        Wire.OrientYBits = 0;
        Wire.OrientZBits = 0;
        Wire.PosXBits = 0;
        Wire.PosYBits = 0;
        Wire.PosZBits = 0;
        Wire.VelXBits = 0;
        Wire.VelYBits = 0;
        Wire.VelZBits = 0;
        Wire.AngVelXBits = 0;
        Wire.AngVelYBits = 0;
        Wire.AngVelZBits = 0;
    }
    PayloadServerCreateCounter Wire;
};

// FLPACKET_SERVER_EXPLODEASTEROIDMINE -- id 0x20031.
class CServerExplodeAsteroidMinePacket : public CDAPacket {
public:
    CServerExplodeAsteroidMinePacket() : CDAPacket(FLPACKET_SERVER_EXPLODEASTEROIDMINE) {
        Wire.MineID = 0;
        Wire.OffsetXBits = 0;
        Wire.OffsetYBits = 0;
        Wire.OffsetZBits = 0;
    }
    PayloadServerExplodeAsteroidMine Wire;
};

// FLPACKET_SERVER_LOADHINT -- id 0x2004d.
class CServerLoadHintPacket : public CDAPacket {
public:
    CServerLoadHintPacket() : CDAPacket(FLPACKET_SERVER_LOADHINT) {
        Wire.Buffer = nullptr;
        Wire.Size = 0;
        Wire.Kind = 0;
    }
    ~CServerLoadHintPacket() override {
        if (Wire.Buffer != nullptr) {
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadServerLoadHint Wire;
};

// FLPACKET_SERVER_SETDIRECTIVE -- id 0x2004e.
class CServerSetDirectivePacket : public CDAPacket {
public:
    CServerSetDirectivePacket() : CDAPacket(FLPACKET_SERVER_SETDIRECTIVE) {
        Wire.Field_0x04 = 0;
        Wire.DockApproachCleared = 0;
        Wire.DelaySeconds = 0.0f;
        Wire.DockObjectID = 0;
        Wire.DockSecondaryObjectID = 0;
        Wire.DockPortIndex = -1;
        Wire.ProxTargetID = 0;
        Wire.ProxNearDist = 0.0f;
        Wire.ProxFarDist = 0.0f;
        Wire.FollowTargetID = 0;
        Wire.FollowDistance = 0.0f;
        Wire.FollowOffset = {0.0f, 0.0f, 0.0f};
        Wire.FollowEngageRange = 0.0f;
        Wire.GotoMode = GOTO_KIND_NONE;
        Wire.GotoDestination = {0.0f, 0.0f, 0.0f};
        Wire.GotoTargetID = 0;
        Wire.SplineP1.XBits = 0;
        Wire.SplineP1.YBits = 0;
        Wire.SplineP1.ZBits = 0;
        Wire.SplineP2.XBits = 0;
        Wire.SplineP2.YBits = 0;
        Wire.SplineP2.ZBits = 0;
        Wire.SplineP0.XBits = 0;
        Wire.SplineP0.YBits = 0;
        Wire.SplineP0.ZBits = 0;
        Wire.SplineP3.XBits = 0;
        Wire.SplineP3.YBits = 0;
        Wire.SplineP3.ZBits = 0;
        Wire.GotoRange = 0.0f;
        Wire.GotoSpeed = 0.0f;
        Wire.GotoFlyThrough = 0;
        Wire.Field_0x8d = 0;
        Wire.GotoCruise = 0;
        Wire.GotoNoCruise = 0;
        Wire.GotoDisableAvoidance = 0;
    }
    PayloadServerSetDirective Wire;
};

// FLPACKET_SERVER_CREATEGUIDED -- id 0x20037.
class CServerCreateGuidedPacket : public CDAPacket {
public:
    CServerCreateGuidedPacket() : CDAPacket(FLPACKET_SERVER_CREATEGUIDED) {
        Wire.PosXBits = 0;
        Wire.PosYBits = 0;
        Wire.PosZBits = 0;
        Wire.OrientWBits = 0x3f800000;         // 1.0f
        Wire.OrientXBits = 0;
        Wire.OrientYBits = 0;
        Wire.OrientZBits = 0;
    }
    PayloadServerCreateGuided Wire;
};

// FLPACKET_SERVER_ITEMTRACTORED -- id 0x20038.
class CServerItemTractoredPacket : public CDAPacket {
public:
    CServerItemTractoredPacket() : CDAPacket(FLPACKET_SERVER_ITEMTRACTORED) {
        Wire.LootID = 0;
        Wire.ShipID = 0;
        Wire.TractorEquipID = 0;
        Wire.UnitsTaken = 0;
    }
    PayloadServerItemTractored Wire;
};

// FLPACKET_SERVER_SETREMOVEITEM -- id 0x2002f.
class CServerSetRemoveItemPacket : public CDAPacket {
public:
    CServerSetRemoveItemPacket() : CDAPacket(FLPACKET_SERVER_SETREMOVEITEM) {
        Wire.ItemID = 0;
        Wire.Count = 0xffffffff;
        Wire.RemoveResult = 0xffffffff;
    }
    ~CServerSetRemoveItemPacket() override {
        // Nothing to free.
    }
    PayloadServerSetRemoveItem Wire;
};

// FLPACKET_SERVER_SETADDITEM -- id 0x2002e.
class CServerSetAddItemPacket : public CDAPacket {
public:
    CServerSetAddItemPacket() : CDAPacket(FLPACKET_SERVER_SETADDITEM) {
        Wire.HardpointSize = 0;
        Wire.Mission = 0;
        Wire.Hardpoint = nullptr;
    }
    ~CServerSetAddItemPacket() override {
        if (Wire.Hardpoint != nullptr) {
            ::operator delete(Wire.Hardpoint);
        }
    }
    PayloadServerSetAddItem Wire;
};

// FLPACKET_SERVER_SETCASH -- id 0x20030.
class CServerSetCashPacket : public CDAPacket {
public:
    CServerSetCashPacket() : CDAPacket(FLPACKET_SERVER_SETCASH) {
    }
    PayloadServerDword Wire;
};

// FLPACKET_SERVER_REQUESTSPACESCRIPT -- id 0x20032.
class CServerRequestSpaceScriptPacket : public CDAPacket {
public:
    CServerRequestSpaceScriptPacket() : CDAPacket(FLPACKET_SERVER_REQUESTSPACESCRIPT) {
        Wire.ObjectID = 0;
        Wire.PosXBits = 0;
        Wire.PosYBits = 0;
        Wire.PosZBits = 0;
        Wire.CameraModeWire = 1;
        Wire.Name = nullptr;
    }
    ~CServerRequestSpaceScriptPacket() override {
        if (Wire.Name != nullptr) {
            ::operator delete(Wire.Name);
        }
    }
    PayloadServerRequestSpaceScript Wire;
};

// FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE -- id 0x20033.
class CServerSetMissionObjectiveStatePacket : public CDAPacket {
public:
    CServerSetMissionObjectiveStatePacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE) {
    }
    PayloadServerSetMissionObjectiveState Wire;
};

// FLPACKET_SERVER_CFGINTERFACENOTIFICATION -- id 0x20047.
class CServerCfgInterfaceNotificationPacket : public CDAPacket {
public:
    CServerCfgInterfaceNotificationPacket() : CDAPacket(FLPACKET_SERVER_CFGINTERFACENOTIFICATION) {
    }
    PayloadServerCfgInterfaceNotification Wire;
};

// FLPACKET_SERVER_MARKOBJ -- id 0x20046.
class CServerMarkObjPacket : public CDAPacket {
public:
    CServerMarkObjPacket() : CDAPacket(FLPACKET_SERVER_MARKOBJ) {
    }
    PayloadServerMarkObj Wire;
};

// FLPACKET_SERVER_SETMISSIONOBJECTIVES -- id 0x20035.
class CServerSetMissionObjectivesPacket : public CDAPacket {
public:
    CServerSetMissionObjectivesPacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONOBJECTIVES) {
        Wire.TextASize = 0;
        Wire.TextABuffer = nullptr;
        Wire.TextBSize = 0;
        Wire.TextBBuffer = nullptr;
        Wire.Count = 0;
        RPCPacketBuildListSentinel(&Wire.Objectives, sizeof(RPCMissionObjectiveNode));
    }
    ~CServerSetMissionObjectivesPacket() override {
        // Every record, its text block before the record itself.
        RPCMissionObjectiveNode* sentinel = Wire.Objectives.Head;
        for (RPCMissionObjectiveNode* node = sentinel->Next; node != sentinel; node = node->Next) {
            RPCMissionObjectiveRecord* record = node->Value;
            if (record != nullptr) {
                if (record->TextBuffer != nullptr) {
                    ::operator delete(record->TextBuffer);
                }
                ::operator delete(record);
            }
        }
        RPCPacketDestroyEmbeddedList(&Wire.Objectives);
        if (Wire.TextBBuffer != nullptr) {
            ::operator delete(Wire.TextBBuffer);
        }
        if (Wire.TextABuffer != nullptr) {
            ::operator delete(Wire.TextABuffer);
        }
    }
    PayloadServerSetMissionObjectives Wire;
};

// FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE -- id 0x20034.
class CServerReplaceMissionObjectivePacket : public CDAPacket {
public:
    CServerReplaceMissionObjectivePacket() : CDAPacket(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE) {
        Wire.TextSize = 0;
        Wire.TextBuffer = nullptr;
    }
    ~CServerReplaceMissionObjectivePacket() override {
        if (Wire.TextBuffer != nullptr) {
            ::operator delete(Wire.TextBuffer);
        }
    }
    PayloadServerReplaceMissionObjective Wire;
};

// FLPACKET_SERVER_SET_STORY_CUE -- id 0x20043.
class CServerSetStoryCuePacket : public CDAPacket {
public:
    CServerSetStoryCuePacket() : CDAPacket(FLPACKET_SERVER_SET_STORY_CUE) {
    }
    PayloadServerDword Wire;
};

// FLPACKET_SERVER_SET_CAMERA -- id 0x2004b.
class CServerSetCameraPacket : public CDAPacket {
public:
    CServerSetCameraPacket() : CDAPacket(FLPACKET_SERVER_SET_CAMERA) {
        Wire.Position = {0.0f, 0.0f, 0.0f};
        Wire.Orient.w = 1.0f;
        Wire.Orient.x = 0.0f;
        Wire.Orient.y = 0.0f;
        Wire.Orient.z = 0.0f;
    }
    PayloadServerSetCamera Wire;
};

// FLPACKET_SERVER_REVERT_CAMERA -- id 0x2004c.
class CServerRevertCameraPacket : public CDAPacket {
public:
    CServerRevertCameraPacket() : CDAPacket(FLPACKET_SERVER_REVERT_CAMERA) {
    }
};

// FLPACKET_SERVER_SET_MISSION_MESSAGE -- id 0x20045.
class CServerSetMissionMessagePacket : public CDAPacket {
public:
    CServerSetMissionMessagePacket() : CDAPacket(FLPACKET_SERVER_SET_MISSION_MESSAGE) {
        Wire.TextSize = 0;
        Wire.TextBuffer = nullptr;
    }
    ~CServerSetMissionMessagePacket() override {
        if (Wire.TextBuffer != nullptr) {
            ::operator delete(Wire.TextBuffer);
        }
    }
    PayloadServerSetMissionMessage Wire;
};

// FLPACKET_SERVER_REPAIROBJECT -- id 0x2003c.
class CServerRepairObjectPacket : public CDAPacket {
public:
    CServerRepairObjectPacket() : CDAPacket(FLPACKET_SERVER_REPAIROBJECT) {
        Wire.ObjectID = 0;
        Wire.EquipID = 0;
        Wire.Points = 0;
    }
    void Dump(std::ostream& out) const override;
    PayloadServerRepairObject Wire;
};

// FLPACKET_SERVER_SETNUMKILLS -- id 0x2003e.
class CServerSetNumKillsPacket : public CDAPacket {
public:
    CServerSetNumKillsPacket() : CDAPacket(FLPACKET_SERVER_SETNUMKILLS) {
    }
    PayloadServerDword Wire;
};

// FLPACKET_SERVER_SETMISSIONSUCCESSES -- id 0x2003f.
class CServerSetMissionSuccessesPacket : public CDAPacket {
public:
    CServerSetMissionSuccessesPacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONSUCCESSES) {
    }
    PayloadServerDword Wire;
};

// FLPACKET_SERVER_SETMISSIONFAILURES -- id 0x20040.
class CServerSetMissionFailuresPacket : public CDAPacket {
public:
    CServerSetMissionFailuresPacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONFAILURES) {
    }
    PayloadServerDword Wire;
};

// FLPACKET_SERVER_BURNFUSE -- id 0x20041.
class CServerBurnFusePacket : public CDAPacket {
public:
    CServerBurnFusePacket() : CDAPacket(FLPACKET_SERVER_BURNFUSE) {
        Wire.SourceID = 0;
        Wire.ObjectID = 0;
        Wire.FuseID = 0;
        Wire.SubObjID = SUBOBJ_ID_NONE;
        Wire.AtTBits = 0;
        Wire.LifetimeBits = 0xbf800000;        // -1.0f
        Wire.Lit = 0;
    }
    PayloadServerBurnFuse Wire;
};

// FLPACKET_SERVER_CREATESOLAR -- id 0x20042.
class CServerCreateSolarPacket : public CRPCCreateObjectPacket {
public:
    // Wire.Header is built first, by RPCCreateObjectWire's constructors (the head, then
    // Common.dll's list and DamageList constructors); the body is the tail. The two padding
    // bytes after MarkedBy, Affiliation and Attitude are not stored by the original
    // constructor and are not stored here.
    CServerCreateSolarPacket() : CRPCCreateObjectPacket(FLPACKET_SERVER_CREATESOLAR) {
        Wire.NameASize = 0;
        Wire.NameABuffer = nullptr;
        Wire.NameBSize = 0;
        Wire.NameBBuffer = nullptr;
        Wire.Destructible = 0;
        Wire.MarkedBy = 0;
    }
    ~CServerCreateSolarPacket() override {
        if (Wire.NameBBuffer != nullptr) {
            ::operator delete(Wire.NameBBuffer);
        }
        if (Wire.NameABuffer != nullptr) {
            ::operator delete(Wire.NameABuffer);
        }
        // Wire.Header's destructor and ~CDAPacket follow.
    }
    PayloadServerCreateSolar Wire;
};

// FLPACKET_SERVER_SETCOLLISIONGROUPS -- id 0x20048.
class CServerSetCollisionGroupsPacket : public CRPCCollisionGroupPacket {
public:
    CServerSetCollisionGroupsPacket() : CRPCCollisionGroupPacket(FLPACKET_SERVER_SETCOLLISIONGROUPS) {
        RPCPacketBuildListSentinel(&Wire, sizeof(RPCCollisionGroupNode));
    }
};

// FLPACKET_SERVER_SETHULLSTATUS -- id 0x20049.
class CServerSetHullStatusPacket : public CDAPacket {
public:
    CServerSetHullStatusPacket() : CDAPacket(FLPACKET_SERVER_SETHULLSTATUS) {
        Wire.HullStatus = 0.0f;
    }
    PayloadServerSetHullStatus Wire;
};

// FLPACKET_SERVER_SETGUIDEDTARGET -- id 0x2004a.
class CServerSetGuidedTargetPacket : public CDAPacket {
public:
    CServerSetGuidedTargetPacket() : CDAPacket(FLPACKET_SERVER_SETGUIDEDTARGET) {
        Wire.GuidedID = 0;
        Wire.TargetID = 0;
        Wire.TargetSubObjID = 0;
    }
    PayloadServerSetGuidedTarget Wire;
};

// FLPACKET_SERVER_SENDCOMM -- id 0x2004f.
class CServerSendCommPacket : public CDAPacket {
public:
    CServerSendCommPacket() : CDAPacket(FLPACKET_SERVER_SENDCOMM) {
        Wire.CommCostume.Head = 0;
        Wire.CommCostume.Body = 0;
        Wire.CommCostume.LeftHand = 0;
        Wire.CommCostume.RightHand = 0;
        Wire.CommCostume.Count = 0;
        Wire.TextIDs = nullptr;
        Wire.ReceiverIsOwnShip = 1;
    }
    ~CServerSendCommPacket() override {
        if (Wire.TextIDs != nullptr) {
            ::operator delete(Wire.TextIDs);
        }
        Wire.TextIDs = nullptr;           // unconditional
    }
    PayloadServerSendComm Wire;
};

// FLPACKET_SERVER_USE_ITEM -- id 0x20051.
class CServerUseItemPacket : public CDAPacket {
public:
    CServerUseItemPacket() : CDAPacket(FLPACKET_SERVER_USE_ITEM) {
        Wire.ObjectID = 0;
        Wire.EquipID = 0;
        Wire.Count = 0;
    }
    PayloadServerUseItem Wire;
};

// FLPACKET_SERVER_SCANNOTIFY -- id 0x20039.
class CServerScanNotifyPacket : public CDAPacket {
public:
    CServerScanNotifyPacket() : CDAPacket(FLPACKET_SERVER_SCANNOTIFY) {
    }
    PayloadServerDwordPair Wire;
};

// FLPACKET_SERVER_PLAYERLIST -- id 0x20052.
class CServerPlayerListPacket : public CDAPacket {
public:
    CServerPlayerListPacket() : CDAPacket(FLPACKET_SERVER_PLAYERLIST) {
        Wire.Kind = PLAYER_LIST_KIND_NONE;
        Wire.Name = nullptr;
        Wire.PlayerID = 0;
        Wire.AlreadyPresent = 0;
    }
    ~CServerPlayerListPacket() override {
        // Zeroes Wire.PlayerID and, after the free, Wire.Name.
        Wire.PlayerID = 0;
        if (Wire.Name != nullptr) {
            ::free(Wire.Name);          // MSVCRT free, not delete
            Wire.Name = nullptr;
        }
    }
    PayloadServerPlayerList Wire;
};

// FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE -- id 0x2003d.
class CServerRemoteObjectCargoUpdatePacket : public CRPCEquipListPacket {
public:
    CServerRemoteObjectCargoUpdatePacket() : CRPCEquipListPacket(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE) {
        EquipHandle = nullptr;
        Flag = 0;
        ObjectID = 0;
    }
    ~CServerRemoteObjectCargoUpdatePacket() override {
        // ~CRPCEquipListPacket frees the handle.
    }
    // The rest of PayloadServerRemoteObjectCargoUpdate; its first field is EquipHandle.
    unsigned char Flag;          // always 1 from Server.dll, never read by the receiver
    unsigned int ObjectID;       // the ship whose cargo is synced
};

// FLPACKET_SERVER_MISCOBJUPDATE -- id 0x20054.
class CServerMiscObjUpdatePacket : public CDAPacket {
public:
    CServerMiscObjUpdatePacket() : CDAPacket(FLPACKET_SERVER_MISCOBJUPDATE) {
        Wire.ObjectID = 0;
        Wire.GroupID = 0;
        Wire.Flags = 0;
        Wire.PlayerID = 0;
        Wire.MissionID = 0;
        Wire.MissionSetBy = 0;
        Wire.Field_0x30 = 0;
        Wire.Affiliation = NO_AFFILIATION;
        Wire.Rank = 0;
        Wire.SystemID = 0;
        Wire.IDCount = 0;
    }
    ~CServerMiscObjUpdatePacket() override {
        // The vector is freed before the string, as in the original: both are std members of
        // the payload, destroyed in reverse declaration order.
    }
    PayloadServerMiscObjUpdate Wire;
};

// FLPACKET_SERVER_FORMATION_UPDATE -- id 0x20053.
class CServerFormationUpdatePacket : public CDAPacket {
public:
    CServerFormationUpdatePacket() : CDAPacket(FLPACKET_SERVER_FORMATION_UPDATE) {
        Wire.LeaderID = 0;
        Wire.Offset = {0.0f, 0.0f, 0.0f};
    }
    PayloadServerFormationUpdate Wire;
};

// FLPACKET_SERVER_OBJECTCARGOUPDATE -- id 0x20055.
class CServerObjectCargoUpdatePacket : public CDAPacket {
public:
    CServerObjectCargoUpdatePacket() : CDAPacket(FLPACKET_SERVER_OBJECTCARGOUPDATE) {
        Wire.ObjectID = 0;
        Wire.ArchID = 0;
        Wire.EquipID = 0;
        Wire.Count = 1;
        Wire.Status = 1.0f;
        Wire.Mission = 0;
    }
    ~CServerObjectCargoUpdatePacket() override {
        // Nothing to free.
    }
    PayloadServerObjectCargoUpdate Wire;
};

// FLPACKET_SERVER_SENDNNMESSAGE -- id 0x20056.
class CServerSendNNMessagePacket : public CDAPacket {
public:
    CServerSendNNMessagePacket() : CDAPacket(FLPACKET_SERVER_SENDNNMESSAGE) {
        Wire.Field_0x00 = 0;
    }
    PayloadServerDword Wire;
};

// FLPACKET_SERVER_SET_MUSIC -- id 0x20057.
class CServerSetMusicPacket : public CDAPacket {
public:
    CServerSetMusicPacket() : CDAPacket(FLPACKET_SERVER_SET_MUSIC) {
    }
    PayloadServerSetMusic Wire;
};

// FLPACKET_SERVER_CANCEL_MUSIC -- id 0x20058.
class CServerCancelMusicPacket : public CDAPacket {
public:
    CServerCancelMusicPacket() : CDAPacket(FLPACKET_SERVER_CANCEL_MUSIC) {
    }
};

// FLPACKET_SERVER_PLAY_SOUND_EFFECT -- id 0x20059.
class CServerPlaySoundEffectPacket : public CDAPacket {
public:
    CServerPlaySoundEffectPacket() : CDAPacket(FLPACKET_SERVER_PLAY_SOUND_EFFECT) {
    }
    PayloadServerDword Wire;
};

// ===========================================================================
// Channel 3 -- the classes registered by RPCRegisterClientPackets, in its registration order.
// ===========================================================================

// FLPACKET_CLIENT_REQCHANGECASH -- id 0x3001c.
class CClientRequestChangeCashPacket : public CDAPacket {
public:
    CClientRequestChangeCashPacket() : CDAPacket(FLPACKET_CLIENT_REQCHANGECASH) {
    }
    PayloadClientDword Wire;
};

// FLPACKET_CLIENT_REQSETCASH -- id 0x3001b.
class CClientRequestSetCashPacket : public CDAPacket {
public:
    CClientRequestSetCashPacket() : CDAPacket(FLPACKET_CLIENT_REQSETCASH) {
    }
    PayloadClientDword Wire;
};

// FLPACKET_CLIENT_REQREMOVEITEM -- id 0x30019.
class CClientRequestRemoveItemPacket : public CDAPacket {
public:
    CClientRequestRemoveItemPacket() : CDAPacket(FLPACKET_CLIENT_REQREMOVEITEM) {
        Wire.EquipID = 0;
        Wire.Count = 0xffffffff;
    }
    ~CClientRequestRemoveItemPacket() override {
        // Nothing to free.
    }
    PayloadClientReqRemoveItem Wire;
};

// FLPACKET_CLIENT_REQMODIFYITEM -- id 0x3001a.
class CClientRequestModifyItemPacket : public CDAPacket {
public:
    CClientRequestModifyItemPacket() : CDAPacket(FLPACKET_CLIENT_REQMODIFYITEM) {
        Wire.Count = 0;
        Wire.HardpointSize = 0;
        Wire.EquipID = 0;
        Wire.Health = 0.0f;
        Wire.Mounted = 0;
        Wire.Hardpoint = nullptr;
    }
    ~CClientRequestModifyItemPacket() override {
        if (Wire.Hardpoint != nullptr) {
            ::operator delete(Wire.Hardpoint);
        }
    }
    PayloadClientReqModifyItem Wire;
};

// FLPACKET_CLIENT_REQCARGO -- id 0x30017.
class CClientRequestCargoPacket : public CRPCEquipListPacket {
public:
    CClientRequestCargoPacket() : CRPCEquipListPacket(FLPACKET_CLIENT_REQCARGO) {
        EquipHandle = nullptr;
    }
    ~CClientRequestCargoPacket() override {
        // ~CRPCEquipListPacket frees the handle.
    }
};

// FLPACKET_CLIENT_REQADDITEM -- id 0x30018.
class CClientRequestAddItemPacket : public CDAPacket {
public:
    CClientRequestAddItemPacket() : CDAPacket(FLPACKET_CLIENT_REQADDITEM) {
        Wire.ArchID = 0;
        Wire.Count = 0;
        Wire.HardpointSize = 0;
        Wire.Health = 0.0f;
        Wire.Mounted = 0;
        Wire.Hardpoint = nullptr;
    }
    ~CClientRequestAddItemPacket() override {
        if (Wire.Hardpoint != nullptr) {
            ::operator delete(Wire.Hardpoint);
        }
    }
    PayloadClientReqAddItem Wire;
};

// FLPACKET_CLIENT_REQSHIPARCH -- id 0x30015.
class CClientRequestShipArchPacket : public CDAPacket {
public:
    CClientRequestShipArchPacket() : CDAPacket(FLPACKET_CLIENT_REQSHIPARCH) {
    }
    PayloadClientDword Wire;
};

// FLPACKET_CLIENT_REQEQUIPMENT -- id 0x30016.
class CClientRequestEquipmentPacket : public CRPCEquipListPacket {
public:
    CClientRequestEquipmentPacket() : CRPCEquipListPacket(FLPACKET_CLIENT_REQEQUIPMENT) {
        EquipHandle = nullptr;
    }
    ~CClientRequestEquipmentPacket() override {
        // ~CRPCEquipListPacket frees the handle.
    }
};

// FLPACKET_CLIENT_MUNCOLLISION -- id 0x30003.
class CClientMunitionCollisionPacket : public CDAPacket {
public:
    CClientMunitionCollisionPacket() : CDAPacket(FLPACKET_CLIENT_MUNCOLLISION) {
        Wire.ProjectileArchID = 0;
        Wire.AttackerID = 0;
        Wire.ObjectID = 0;
        Wire.SubObjID = SUBOBJ_ID_NONE;
        Wire.HitPosX = 0;
        Wire.HitPosY = 0;
        Wire.HitPosZ = 0;
    }
    PayloadClientMunCollision Wire;
};

// FLPACKET_CLIENT_BADLANDSOBJCOLLISION -- id 0x3003d.
class CClientBadlandsObjectCollisionPacket : public CDAPacket {
public:
    CClientBadlandsObjectCollisionPacket() : CDAPacket(FLPACKET_CLIENT_BADLANDSOBJCOLLISION) {
        Wire.ObjectID = 0;
        Wire.SubObjID = 0;
        Wire.BadLandsObjID = 0;
    }
    PayloadClientBadLandsObjCollision Wire;
};

// FLPACKET_CLIENT_OBJCOLLISION -- id 0x3000c.
class CClientObjectCollisionPacket : public CDAPacket {
public:
    CClientObjectCollisionPacket() : CDAPacket(FLPACKET_CLIENT_OBJCOLLISION) {
        Wire.ObjectID = 0;
        Wire.SubObjID = 0;
        Wire.TargetObjectID = 0;
        Wire.TargetSubObjID = 0;
        Wire.DamageBits = 0;
    }
    PayloadClientObjCollision Wire;
};

// FLPACKET_CLIENT_REQUEST_EVENT -- id 0x30031.
class CClientRequestEventPacket : public CDAPacket {
public:
    CClientRequestEventPacket() : CDAPacket(FLPACKET_CLIENT_REQUEST_EVENT) {
    }
    PayloadClientRequestEvent Wire;
};

// FLPACKET_CLIENT_REQUEST_CANCEL -- id 0x30032.
class CClientRequestCancelPacket : public CDAPacket {
public:
    CClientRequestCancelPacket() : CDAPacket(FLPACKET_CLIENT_REQUEST_CANCEL) {
    }
    PayloadClientRequestCancel Wire;
};

// FLPACKET_CLIENT_CARGOSCAN -- id 0x3002b.
class CClientCargoScanPacket : public CDAPacket {
public:
    CClientCargoScanPacket() : CDAPacket(FLPACKET_CLIENT_CARGOSCAN) {
    }
    PayloadClientScanCargo Wire;
};

// FLPACKET_CLIENT_REQUESTLAUNCH -- id 0x30004.
class CClientRequestLaunchPacket : public CDAPacket {
public:
    CClientRequestLaunchPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTLAUNCH) {
    }
    void Dump(std::ostream& out) const override;
    PayloadClientDword Wire;
};

// FLPACKET_CLIENT_REQUESTCHARINFO -- id 0x30005.
class CClientRequestCharInfoPacket : public CDAPacket {
public:
    CClientRequestCharInfoPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTCHARINFO) {
    }
};

// FLPACKET_CLIENT_SKIP_AUTOSAVE -- id 0x30042.
class CClientSkipAutosavePacket : public CDAPacket {
public:
    CClientSkipAutosavePacket() : CDAPacket(FLPACKET_CLIENT_SKIP_AUTOSAVE) {
    }
};

// FLPACKET_CLIENT_SELECTCHARACTER -- id 0x30006.
class CClientSelectCharacterPacket : public CRPCCharacterIDPacket {
public:
    CClientSelectCharacterPacket() : CRPCCharacterIDPacket(FLPACKET_CLIENT_SELECTCHARACTER) {
        CharacterID[0] = 0;
    }
};

// FLPACKET_CLIENT_COMMCOMPLETE -- id 0x30037.
class CClientCommCompletePacket : public CDAPacket {
public:
    CClientCommCompletePacket() : CDAPacket(FLPACKET_CLIENT_COMMCOMPLETE) {
    }
    PayloadClientCommComplete Wire;
};

// FLPACKET_CLIENT_REQUESTNEWCHARINFO -- id 0x30038.
class CClientRequestNewCharInfoPacket : public CDAPacket {
public:
    CClientRequestNewCharInfoPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTNEWCHARINFO) {
    }
};

// FLPACKET_CLIENT_CREATENEWCHAR -- id 0x30039.
class CClientCreateNewCharacterPacket : public CDAPacket {
public:
    CClientCreateNewCharacterPacket() : CDAPacket(FLPACKET_CLIENT_CREATENEWCHAR) {
    }
    void Dump(std::ostream& out) const override;
    PayloadClientCreateNewChar Wire;
};

// FLPACKET_CLIENT_DESTROYCHAR -- id 0x3003a.
class CClientDestroyCharacterPacket : public CRPCCharacterIDPacket {
public:
    CClientDestroyCharacterPacket() : CRPCCharacterIDPacket(FLPACKET_CLIENT_DESTROYCHAR) {
        CharacterID[0] = 0;
    }
};

// FLPACKET_CLIENT_LOGIN -- id 0x30001.
class CClientLoginPacket : public CDAPacket {
public:
    CClientLoginPacket() : CDAPacket(FLPACKET_CLIENT_LOGIN) {
    }
    void Dump(std::ostream& out) const override;
    PayloadClientLogin Wire;
};

// FLPACKET_CLIENT_ENTERBASE -- id 0x30007.
class CClientEnterBasePacket : public CDAPacket {
public:
    CClientEnterBasePacket() : CDAPacket(FLPACKET_CLIENT_ENTERBASE) {
    }
    PayloadClientDword Wire;
};

// FLPACKET_CLIENT_REQUESTBASEINFO -- id 0x30008.
class CClientRequestBaseInfoPacket : public CDAPacket {
public:
    CClientRequestBaseInfoPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTBASEINFO) {
    }
    PayloadClientInfoRequest Wire;
};

// FLPACKET_CLIENT_REQUESTLOCATIONINFO -- id 0x30009.
class CClientRequestLocationInfoPacket : public CDAPacket {
public:
    CClientRequestLocationInfoPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTLOCATIONINFO) {
    }
    PayloadClientInfoRequest Wire;
};

// FLPACKET_CLIENT_GFREQUESTSHIPINFO -- id 0x3000a.
class CClientGFRequestShipInfoPacket : public CDAPacket {
public:
    CClientGFRequestShipInfoPacket() : CDAPacket(FLPACKET_CLIENT_GFREQUESTSHIPINFO) {
    }
};

// FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE -- id 0x3000b.
class CClientSystemSwitchOutCompletePacket : public CDAPacket {
public:
    CClientSystemSwitchOutCompletePacket() : CDAPacket(FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE) {
    }
    PayloadClientDword Wire;
};

// FLPACKET_CLIENT_EXITBASE -- id 0x3000d.
class CClientExitBasePacket : public CDAPacket {
public:
    CClientExitBasePacket() : CDAPacket(FLPACKET_CLIENT_EXITBASE) {
    }
    PayloadClientDword Wire;
};

// FLPACKET_CLIENT_ENTERLOCATION -- id 0x3000e.
class CClientEnterLocationPacket : public CDAPacket {
public:
    CClientEnterLocationPacket() : CDAPacket(FLPACKET_CLIENT_ENTERLOCATION) {
    }
    PayloadClientDword Wire;
};

// FLPACKET_CLIENT_EXITLOCATION -- id 0x3000f.
class CClientExitLocationPacket : public CDAPacket {
public:
    CClientExitLocationPacket() : CDAPacket(FLPACKET_CLIENT_EXITLOCATION) {
    }
    PayloadClientDword Wire;
};

// FLPACKET_CLIENT_REQUESTCREATESHIP -- id 0x30010.
class CClientRequestCreateShipPacket : public CDAPacket {
public:
    CClientRequestCreateShipPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTCREATESHIP) {
    }
};

// FLPACKET_CLIENT_INTERFACEITEMUSED -- id 0x30035.
class CClientInterfaceItemUsedPacket : public CDAPacket {
public:
    CClientInterfaceItemUsedPacket() : CDAPacket(FLPACKET_CLIENT_INTERFACEITEMUSED) {
    }
    PayloadClientDword Wire;
};

// FLPACKET_CLIENT_RTCDONE -- id 0x30047.
class CClientRTCDonePacket : public CDAPacket {
public:
    CClientRTCDonePacket() : CDAPacket(FLPACKET_CLIENT_RTCDONE) {
        Wire.Field_0x00 = 0;
    }
    PayloadClientDword Wire;
};

// FLPACKET_CLIENT_ABORT_MISSION -- id 0x30041.
class CClientAbortMissionPacket : public CDAPacket {
public:
    CClientAbortMissionPacket() : CDAPacket(FLPACKET_CLIENT_ABORT_MISSION) {
    }
    PayloadClientDword Wire;
};

// FLPACKET_CLIENT_LAUNCHCOMPLETE -- id 0x3003e.
class CClientLaunchCompletePacket : public CDAPacket {
public:
    CClientLaunchCompletePacket() : CDAPacket(FLPACKET_CLIENT_LAUNCHCOMPLETE) {
    }
    PayloadClientLaunchComplete Wire;
};

// FLPACKET_CLIENT_JUMPINCOMPLETE -- id 0x30043.
class CClientJumpInCompletePacket : public CDAPacket {
public:
    CClientJumpInCompletePacket() : CDAPacket(FLPACKET_CLIENT_JUMPINCOMPLETE) {
        Wire.SystemID = 0;
        Wire.ShipID = 0;
    }
    PayloadClientJumpInComplete Wire;
};

// FLPACKET_CLIENT_HAIL -- id 0x3003f.
class CClientHailPacket : public CDAPacket {
public:
    CClientHailPacket() : CDAPacket(FLPACKET_CLIENT_HAIL) {
        Wire.ShipID = 0;
        Wire.TargetID = 0;
        Wire.SystemID = 0;
    }
    PayloadClientHail Wire;
};

// FLPACKET_CLIENT_GFGOODBUY -- id 0x30012.
class CClientGFGoodBuyPacket : public CDAPacket {
public:
    CClientGFGoodBuyPacket() : CDAPacket(FLPACKET_CLIENT_GFGOODBUY) {
    }
    PayloadClientGFGoodBuy Wire;
};

// FLPACKET_CLIENT_GFGOODSELL -- id 0x30011.
class CClientGFGoodSellPacket : public CDAPacket {
public:
    CClientGFGoodSellPacket() : CDAPacket(FLPACKET_CLIENT_GFGOODSELL) {
    }
    PayloadClientDwordTriple Wire;
};

// FLPACKET_CLIENT_GFGOODVAPORIZED -- id 0x3003c.
class CClientGFGoodVaporizedPacket : public CDAPacket {
public:
    CClientGFGoodVaporizedPacket() : CDAPacket(FLPACKET_CLIENT_GFGOODVAPORIZED) {
    }
    PayloadClientDwordTriple Wire;
};

// FLPACKET_CLIENT_GFSELECTOBJECT -- id 0x30013.
class CClientGFSelectObjectPacket : public CDAPacket {
public:
    CClientGFSelectObjectPacket() : CDAPacket(FLPACKET_CLIENT_GFSELECTOBJECT) {
    }
    PayloadClientDword Wire;
};

// FLPACKET_CLIENT_SAVEGAME -- id 0x3001e.
class CClientSaveGamePacket : public CDAPacket {
public:
    CClientSaveGamePacket() : CDAPacket(FLPACKET_CLIENT_SAVEGAME) {
        Wire.CharID[0] = 0;
    }
    ~CClientSaveGamePacket() override {
        if (Wire.Description != nullptr) {
            ::operator delete(Wire.Description);
        }
    }
    PayloadClientSaveGame Wire;
};

// FLPACKET_CLIENT_MINEASTEROID -- id 0x30020.
class CClientMineAsteroidPacket : public CDAPacket {
public:
    CClientMineAsteroidPacket() : CDAPacket(FLPACKET_CLIENT_MINEASTEROID) {
        Wire.PositionX = 0.0f;
        Wire.PositionY = 0.0f;
        Wire.PositionZ = 0.0f;
    }
    PayloadClientMineAsteroid Wire;
};

// FLPACKET_CLIENT_MISSIONRESPONSE -- id 0x30014.
class CClientMissionResponsePacket : public CDAPacket {
public:
    CClientMissionResponsePacket() : CDAPacket(FLPACKET_CLIENT_MISSIONRESPONSE) {
    }
    PayloadClientMissionResponse Wire;
};

// FLPACKET_CLIENT_TRADERESPONSE -- id 0x30027.
class CClientTradeResponsePacket : public CDAPacket {
public:
    CClientTradeResponsePacket() : CDAPacket(FLPACKET_CLIENT_TRADERESPONSE) {
        Wire.Size = 0;
        Wire.Buffer = nullptr;
    }
    ~CClientTradeResponsePacket() override {
        ::operator delete(Wire.Buffer);   // no test
        Wire.Buffer = nullptr;
    }
    PayloadClientBlob Wire;
};

// FLPACKET_CLIENT_DBGCREATESHIP -- id 0x30022.
class CClientDebugCreateShipPacket : public CDAPacket {
public:
    CClientDebugCreateShipPacket() : CDAPacket(FLPACKET_CLIENT_DBGCREATESHIP) {
        Wire.Field_0x14 = {0.0f, 0.0f, 0.0f};
        Wire.Field_0x20 = {0.0f, 0.0f, 0.0f};
        Wire.Orientation.w = 1.0f;
        Wire.Orientation.x = 0.0f;
        Wire.Orientation.y = 0.0f;
        Wire.Orientation.z = 0.0f;
        Wire.Field_0x3c = 0;
        Wire.NameChars = nullptr;
        Wire.NameCharCount = 0;
        Wire.BlockASize = 0;
        Wire.BlockBSize = 0;
        Wire.DwordArray = nullptr;
        Wire.DwordArrayCount = 0;
        Wire.Field_0x5c = 0;
        Wire.Field_0x58 = 0;
        Wire.Field_0x54 = 0;
        Wire.Field_0x50 = 0;
        Wire.BlockA = nullptr;
        Wire.BlockB = nullptr;
    }
    ~CClientDebugCreateShipPacket() override {
        if (Wire.NameChars != nullptr) {
            ::operator delete(Wire.NameChars);
        }
        if (Wire.BlockA != nullptr) {
            ::operator delete(Wire.BlockA);
        }
        if (Wire.BlockB != nullptr) {
            ::operator delete(Wire.BlockB);
        }
        if (Wire.DwordArray != nullptr) {
            ::operator delete(Wire.DwordArray);
        }
    }
    PayloadClientDbgCreateShip Wire;
};

// FLPACKET_CLIENT_DBGLOADSYSTEM -- id 0x30023.
class CClientDebugLoadSystemPacket : public CDAPacket {
public:
    CClientDebugLoadSystemPacket() : CDAPacket(FLPACKET_CLIENT_DBGLOADSYSTEM) {
        Wire.Buffer = nullptr;
        Wire.Size = 0;
    }
    ~CClientDebugLoadSystemPacket() override {
        if (Wire.Buffer != nullptr) {
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadServerBlobReversed Wire;
};

// FLPACKET_CLIENT_DBGFREESYSTEM -- id 0x3002e.
class CClientDebugFreeSystemPacket : public CDAPacket {
public:
    CClientDebugFreeSystemPacket() : CDAPacket(FLPACKET_CLIENT_DBGFREESYSTEM) {
    }
    ~CClientDebugFreeSystemPacket() override {
        // Nothing to free.
    }
};

// FLPACKET_CLIENT_DOCK -- id 0x30024.
class CClientDockPacket : public CDAPacket {
public:
    CClientDockPacket() : CDAPacket(FLPACKET_CLIENT_DOCK) {
    }
    PayloadClientDword Wire;
};

// FLPACKET_CLIENT_DBGCONSOLE -- id 0x3002d.
class CClientDebugConsolePacket : public CDAPacket {
public:
    CClientDebugConsolePacket() : CDAPacket(FLPACKET_CLIENT_DBGCONSOLE) {
        Wire.Field_0x00 = 0;
    }
    PayloadClientDbgConsole Wire;
};

// FLPACKET_CLIENT_DBGDESTROYOBJECT -- id 0x30025.
class CClientDebugDestroyObjectPacket : public CDAPacket {
public:
    CClientDebugDestroyObjectPacket() : CDAPacket(FLPACKET_CLIENT_DBGDESTROYOBJECT) {
    }
    PayloadClientDbgDestroyObject Wire;
};

// FLPACKET_CLIENT_DBGRELOCATE_SHIP -- id 0x30030.
class CClientDebugRelocateShipPacket : public CDAPacket {
public:
    CClientDebugRelocateShipPacket() : CDAPacket(FLPACKET_CLIENT_DBGRELOCATE_SHIP) {
        Wire.XBits = 0;
        Wire.YBits = 0;
        Wire.ZBits = 0;
    }
    PayloadServerFourDwords Wire;
};

// FLPACKET_CLIENT_SETMANEUVER -- id 0x3002f.
class CClientSetManeuverPacket : public CDAPacket {
public:
    CClientSetManeuverPacket() : CDAPacket(FLPACKET_CLIENT_SETMANEUVER) {
        Wire.Field_0x00 = 0;
        Wire.Field_0x04 = 0;
        Wire.Field_0x08 = 0;
    }
    PayloadClientDwordTriple Wire;
};

// FLPACKET_CLIENT_REQCOLLISIONGROUPS -- id 0x30036.
class CClientRequestCollisionGroupsPacket : public CRPCCollisionGroupPacket {
public:
    CClientRequestCollisionGroupsPacket() : CRPCCollisionGroupPacket(FLPACKET_CLIENT_REQCOLLISIONGROUPS) {
        RPCPacketBuildListSentinel(&Wire, sizeof(RPCCollisionGroupNode));
    }
};

// FLPACKET_CLIENT_REQHULLSTATUS -- id 0x3003b.
class CClientRequestHullStatusPacket : public CDAPacket {
public:
    CClientRequestHullStatusPacket() : CDAPacket(FLPACKET_CLIENT_REQHULLSTATUS) {
        Wire.Field_0x00 = 0.0f;
    }
    PayloadClientFloat Wire;
};

// FLPACKET_CLIENT_REQUEST_USE_ITEM -- id 0x30040.
class CClientRequestUseItemPacket : public CDAPacket {
public:
    CClientRequestUseItemPacket() : CDAPacket(FLPACKET_CLIENT_REQUEST_USE_ITEM) {
        Wire.ObjectID = 0;
        Wire.ItemID = 0;
        Wire.Count = 0;
    }
    PayloadClientUseItem Wire;
};

// FLPACKET_CLIENT_REQINVINCIBILITY -- id 0x30044.
class CClientRequestInvincibilityPacket : public CDAPacket {
public:
    CClientRequestInvincibilityPacket() : CDAPacket(FLPACKET_CLIENT_REQINVINCIBILITY) {
        Wire.ShipID = 0;
        Wire.Reason = 0;
        Wire.Invincible = 0;
    }
    PayloadClientInvincibility Wire;
};

// FLPACKET_CLIENT_MISSIONSAVEB -- id 0x30045.
class CClientMissionSaveBPacket : public CDAPacket {
public:
    CClientMissionSaveBPacket() : CDAPacket(FLPACKET_CLIENT_MISSIONSAVEB) {
    }
    PayloadClientDword Wire;
};

// FLPACKET_CLIENT_REQDIFFICULTYSCALE -- id 0x30046.
class CClientRequestDifficultyScalePacket : public CDAPacket {
public:
    CClientRequestDifficultyScalePacket() : CDAPacket(FLPACKET_CLIENT_REQDIFFICULTYSCALE) {
        Wire.Field_0x00 = 1.0f;
    }
    PayloadClientFloat Wire;
};
