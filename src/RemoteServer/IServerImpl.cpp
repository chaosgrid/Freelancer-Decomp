// RemoteServer's IServerImpl, the IServer the game calls to talk to a remote server: each method
// serializes its arguments into a common or client packet and sends it. Also the packet
// dispatch for received data. RemoteServer.dll runs in the game client, which loads it for every
// multiplayer game; the server process talks to its clients through RemoteClient.dll.
//
// Retail: RemoteServer.dll, class IServerImpl.

#define RPCLOCAL_EXPORTS
#include <windows.h>
#include "RPC/IServerImpl.h"
#include "RPC/Packet.h"
#include "../RemoteCommon/ClientPacketCodecs.h"
#include "../RemoteCommon/CommonPacketCodecs.h"
#include "../RemoteCommon/ServerChannelCodecs.h"
#include "Common/EquipDesc.h"
#include <string.h>
#include <cwchar>
#include <new>

// Retail remoteserver.dll ??0IServerImpl@@QAE@XZ (.text:06bd11b0); m_PacketFactory (+0x8) starts null.
// The connection's Startup creates the factory and installs the packet registries.
IServerImpl::IServerImpl() : m_PacketFactory(nullptr) {}
IServerImpl::IServerImpl(const IServerImpl& other) { m_PacketFactory = other.m_PacketFactory; }
IServerImpl& IServerImpl::operator=(const IServerImpl& other) { m_PacketFactory = other.m_PacketFactory; return *this; }
void IServerImpl::GetServerStats(ServerStats& stats) {}

// 06bd8140. The packet owns its copy of all hardpoint IDs.
void IServerImpl::FireWeapon(unsigned int playerID, const FireWeaponInfo& info) {
    CFireWeaponPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_FIREWEAPON, &typedPacket) != 0)
        return;
    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_TargetPos = info.targetPos;
    typedPacket->m_Hardpoints = info.hardpoints;
    PushToServer(typedPacket);
}

void IServerImpl::ActivateEquip(unsigned int playerID, const ActivateEquipInfo& info) {
    CActivateEquipPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_ACTIVATEEQUIP, &typedPacket) != 0)
        return;
    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_EquipID = info.equipID;
    typedPacket->m_Active = info.activate;
    PushToServer(typedPacket);
}

void IServerImpl::ActivateCruise(unsigned int playerID, const ActivateCruiseInfo& info) {
    CActivateCruisePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_ACTIVATECRUISE, &typedPacket) != 0)
        return;
    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_Active = info.activate;
    typedPacket->m_DisruptCruise = info.disruptCruise;
    PushToServer(typedPacket);
}

void IServerImpl::ActivateThrusters(unsigned int playerID, const ActivateThrustersInfo& info) {
    CActivateThrustersPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_ACTIVATETHRUSTERS, &typedPacket) != 0)
        return;
    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_Active = info.activate;
    PushToServer(typedPacket);
}

void IServerImpl::SetTarget(unsigned int playerID, const SetTargetInfo& info) {
    CSetTargetPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SETTARGET, &typedPacket) != 0)
        return;
    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_TargetID = info.targetObjectID;
    typedPacket->m_SubObjID = info.subObjID;
    typedPacket->m_TargetSubObjID = info.targetSubObjID;
    PushToServer(typedPacket);
}

void IServerImpl::TractorObjects(unsigned int playerID, const TractorObjectsInfo& info) {
    CTractorObjectsPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_TRACTOROBJECTS, &typedPacket) != 0)
        return;
    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_TractorEquipID = info.tractorEquipID;
    typedPacket->m_TargetIDs = info.targetIDs;
    PushToServer(typedPacket);
}

void IServerImpl::GoTradelane(unsigned int playerID, const GoTradelaneInfo& info) {
    CGoTradeLanePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_GOTRADELANE, &typedPacket) != 0)
        return;
    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_TradelaneRing1 = info.tradelaneRing1;
    typedPacket->m_TradelaneRing2 = info.tradelaneRing2;
    typedPacket->m_MidLane = info.midLane;
    PushToServer(typedPacket);
}

void IServerImpl::StopTradelane(unsigned int sessionID, unsigned int shipID, unsigned int tradelaneRing1, unsigned int tradelaneRing2) {
    CStopTradeLanePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_STOPTRADELANE, &typedPacket) != 0)
        return;
    typedPacket->m_ShipID = shipID;
    typedPacket->m_TradeLaneRing1 = tradelaneRing1;
    typedPacket->m_TradeLaneRing2 = tradelaneRing2;
    PushToServer(typedPacket);
}

void IServerImpl::JettisonCargo(unsigned int playerID, const JettisonCargoInfo& info) {
    CJettisonCargoPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_JETTISONCARGO, &typedPacket) != 0)
        return;
    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_ItemID = info.itemID;
    typedPacket->m_Count = info.count;
    PushToServer(typedPacket);
}

bool IServerImpl::Startup(const StartupInfo& info) {
    return false;
}

void IServerImpl::Shutdown() {
}

int IServerImpl::Update() {
    return 1;
}

void IServerImpl::ElapseTime(float dt) {
}

void IServerImpl::SetActiveConnection(FLConnection conn) {
}

// 06bd9df0: the exported base answers true without reading either connection.
bool IServerImpl::SwapConnections(FLConnection connA, FLConnection connB) {
    return true;
}

void IServerImpl::Connect(const char* serverName, unsigned short* password) {
}

void IServerImpl::DisConnect(unsigned int sessionID, FLConnection type) {
}

void IServerImpl::OnConnect(unsigned int sessionID) {
}

void IServerImpl::Login(const LoginInfo& info, unsigned int sessionID) {
    CClientLoginPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_LOGIN, &typedPacket) != 0)
        return;
    std::wcscpy(typedPacket->m_AccountName, info.accountName);
    std::wcscpy(typedPacket->m_Password, info.password);
    typedPacket->m_CreateFlag = (unsigned char)info.createFlag;
    PushToServer(typedPacket);
}

void IServerImpl::CharacterInfoReq(unsigned int sessionID, bool sendEmpty) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUESTCHARINFO, &packet) == 0) {
        PushToServer(packet);
    }
}

void IServerImpl::CharacterSelect(const CharacterID& charID, unsigned int sessionID) {
    CSelectCharacterPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_SELECTCHARACTER, &typedPacket) != 0)
        return;
    typedPacket->m_CharacterID = charID;
    PushToServer(typedPacket);
}

void IServerImpl::NewCharacterInfoReq(unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUESTNEWCHARINFO, &packet) == 0) {
        PushToServer(packet);
    }
}

void IServerImpl::CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID) {
    CCreateNewCharacterPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_CREATENEWCHAR, &typedPacket) != 0)
        return;
    wchar_t name[64];
    std::wcsncpy(name, info.name, 64);
    const unsigned int factionID = info.factionID;
    const unsigned int baseID = info.baseID;
    const unsigned int packageID = info.packageID;
    const unsigned int pilotID = info.pilotID;
    name[63] = L'\0';
    memcpy(typedPacket->m_Name, name, sizeof(name));
    typedPacket->m_FactionID = factionID;
    typedPacket->m_BaseID = baseID;
    typedPacket->m_PackageID = packageID;
    typedPacket->m_PilotID = pilotID;
    PushToServer(typedPacket);
}

void IServerImpl::DestroyCharacter(const CharacterID& charID, unsigned int sessionID) {
    CDestroyCharacterPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_DESTROYCHAR, &typedPacket) != 0)
        return;
    typedPacket->m_CharacterID = charID;
    PushToServer(typedPacket);
}

void IServerImpl::CharacterSkipAutosave(unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_SKIP_AUTOSAVE, &packet) == 0) {
        PushToServer(packet);
    }
}

void IServerImpl::ReqShipArch(unsigned int archID, unsigned int sessionID) {
    CRequestShipArchPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQSHIPARCH, &typedPacket) != 0)
        return;
    typedPacket->m_Value = archID;
    PushToServer(typedPacket);
}

void IServerImpl::ReqHullStatus(float hullStatus, unsigned int sessionID) {
    CRequestHullStatusPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQHULLSTATUS, &typedPacket) != 0)
        return;
    typedPacket->m_Value = hullStatus;
    PushToServer(typedPacket);
}

void IServerImpl::ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, unsigned int sessionID) {
    CRequestCollisionGroupsPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQCOLLISIONGROUPS, &typedPacket) != 0)
        return;
    typedPacket->m_Groups = groups;
    PushToServer(typedPacket);
}

void IServerImpl::ReqEquipment(const EquipDescList& equipment, unsigned int sessionID) {
    CRequestEquipmentPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQEQUIPMENT, &typedPacket) != 0)
        return;
    RPCServerEquipHandle records;
    const std::list<EquipDesc>::const_iterator end = equipment.m_Items.end();
    for (std::list<EquipDesc>::const_iterator it = equipment.m_Items.begin(); it != end; ++it) {
        const EquipDesc& desc = *it;
        // The null test only skips the zero stores; a failed allocation is written through,
        // as in retail (06bd736a).
        RPCEquipWireRecord* record = static_cast<RPCEquipWireRecord*>(
            ::operator new(sizeof(RPCEquipWireRecord), std::nothrow));
        if (record != nullptr) {
            record->archID = 0;
            record->count = 0;
            record->health = 0.0f;
            record->id = 0;
            record->equipped = 0;
            record->mission = 0;
            record->hardpointSize = 0;
            record->hardpoint = nullptr;
        }
        record->archID = desc.m_ArchID;
        record->count = desc.m_Count;
        std::memcpy(&record->health, &desc.m_Health, sizeof(record->health));
        record->id = desc.m_ID;
        record->equipped = desc.m_Equipped;
        if (!desc.IsInternal()) {
            const unsigned int length = (unsigned int)std::strlen(desc.m_Hardpoint) + 1;
            record->hardpointSize = (unsigned short)length;
            record->hardpoint = static_cast<char*>(
                ::operator new(record->hardpointSize, std::nothrow));
            std::strcpy(record->hardpoint, desc.m_Hardpoint);
        }
        records.PushBack(record);
    }
    typedPacket->AssignEquipment(records);
    PushToServer(typedPacket);
}

void IServerImpl::ReqCargo(const EquipDescList& cargo, unsigned int sessionID) {
    CRequestCargoPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQCARGO, &typedPacket) != 0)
        return;
    RPCServerEquipHandle records;
    const std::list<EquipDesc>::const_iterator end = cargo.m_Items.end();
    for (std::list<EquipDesc>::const_iterator it = cargo.m_Items.begin(); it != end; ++it) {
        const EquipDesc& desc = *it;
        // The null test only skips the zero stores; a failed allocation is written through,
        // as in retail (06bd74ba).
        RPCEquipWireRecord* record = static_cast<RPCEquipWireRecord*>(
            ::operator new(sizeof(RPCEquipWireRecord), std::nothrow));
        if (record != nullptr) {
            record->archID = 0;
            record->count = 0;
            record->health = 0.0f;
            record->id = 0;
            record->equipped = 0;
            record->mission = 0;
            record->hardpointSize = 0;
            record->hardpoint = nullptr;
        }
        record->archID = desc.m_ArchID;
        record->count = desc.m_Count;
        std::memcpy(&record->health, &desc.m_Health, sizeof(record->health));
        record->id = desc.m_ID;
        record->equipped = desc.m_Equipped;
        if (!desc.IsInternal()) {
            const unsigned int length = (unsigned int)std::strlen(desc.m_Hardpoint) + 1;
            record->hardpointSize = (unsigned short)length;
            record->hardpoint = static_cast<char*>(
                ::operator new(record->hardpointSize, std::nothrow));
            std::strcpy(record->hardpoint, desc.m_Hardpoint);
        }
        records.PushBack(record);
    }
    typedPacket->AssignEquipment(records);
    PushToServer(typedPacket);
}

void IServerImpl::ReqAddItem(unsigned int archID, const char* hardpoint, int count, float health, unsigned char mounted, unsigned int sessionID) {
    CRequestAddItemPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQADDITEM, &typedPacket) != 0)
        return;
    // 06bd75bd: retail loads the float before both integer stores and stores it after them.
    typedPacket->m_ArchID = archID;
    typedPacket->m_Count = count;
    typedPacket->m_Health = health;
    typedPacket->m_Mounted = mounted;
    typedPacket->CopyHardpoint(hardpoint, (unsigned int)(strlen(hardpoint) + 1));
    PushToServer(typedPacket);
}

void IServerImpl::ReqRemoveItem(unsigned short equipID, int count, unsigned int sessionID) {
    CRequestRemoveItemPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQREMOVEITEM, &typedPacket) != 0)
        return;
    typedPacket->m_EquipID = equipID;
    typedPacket->m_Count = count;
    PushToServer(typedPacket);
}

void IServerImpl::ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health, unsigned char mounted, unsigned int sessionID) {
    CRequestModifyItemPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQMODIFYITEM, &typedPacket) != 0)
        return;
    // 06bd768d: as in ReqAddItem; the unsigned short id is zero-extended.
    typedPacket->m_EquipID = equipID;
    typedPacket->m_Count = count;
    typedPacket->m_Health = health;
    typedPacket->m_Mounted = mounted;
    typedPacket->CopyHardpoint(hardpoint, (unsigned int)(strlen(hardpoint) + 1));
    PushToServer(typedPacket);
}

void IServerImpl::ReqSetCash(int cash, unsigned int sessionID) {
    CRequestSetCashPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQSETCASH, &typedPacket) != 0)
        return;
    typedPacket->m_Value = cash;
    PushToServer(typedPacket);
}

void IServerImpl::ReqChangeCash(int delta, unsigned int sessionID) {
    CRequestChangeCashPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQCHANGECASH, &typedPacket) != 0)
        return;
    typedPacket->m_Value = delta;
    PushToServer(typedPacket);
}

void IServerImpl::BaseEnter(unsigned int baseID, unsigned int sessionID) {
    CEnterBasePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_ENTERBASE, &typedPacket) != 0)
        return;
    typedPacket->m_Value = baseID;
    PushToServer(typedPacket);
}

void IServerImpl::BaseExit(unsigned int baseID, unsigned int sessionID) {
    CExitBasePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_EXITBASE, &typedPacket) != 0)
        return;
    typedPacket->m_Value = baseID;
    PushToServer(typedPacket);
}

void IServerImpl::LocationEnter(unsigned int locationID, unsigned int sessionID) {
    CEnterLocationPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_ENTERLOCATION, &typedPacket) != 0)
        return;
    typedPacket->m_Value = locationID;
    PushToServer(typedPacket);
}

void IServerImpl::LocationExit(unsigned int locationID, unsigned int sessionID) {
    CExitLocationPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_EXITLOCATION, &typedPacket) != 0)
        return;
    typedPacket->m_Value = locationID;
    PushToServer(typedPacket);
}

void IServerImpl::BaseInfoRequest(unsigned int baseID, unsigned int sessionID, bool full) {
    CRequestBaseInfoPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUESTBASEINFO, &typedPacket) != 0)
        return;
    typedPacket->m_ID = baseID;
    typedPacket->m_Full = full;
    PushToServer(typedPacket);
}

void IServerImpl::LocationInfoRequest(unsigned int locationID, unsigned int sessionID, bool full) {
    CRequestLocationInfoPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUESTLOCATIONINFO, &typedPacket) != 0)
        return;
    typedPacket->m_ID = locationID;
    typedPacket->m_Full = full;
    PushToServer(typedPacket);
}

void IServerImpl::GFObjSelect(unsigned int objectID, unsigned int sessionID) {
    CGFSelectObjectPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_GFSELECTOBJECT, &typedPacket) != 0)
        return;
    typedPacket->m_Value = objectID;
    PushToServer(typedPacket);
}

void IServerImpl::GFGoodVaporized(const GFGoodVaporizedInfo& info, unsigned int sessionID) {
    CGFGoodVaporizedPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_GFGOODVAPORIZED, &typedPacket) != 0)
        return;
    typedPacket->Field_0x00 = info.Field_0x00;
    typedPacket->Field_0x04 = info.Field_0x04;
    typedPacket->Field_0x08 = info.Field_0x08;
    PushToServer(typedPacket);
}

void IServerImpl::MissionResponse(unsigned int offerID, unsigned long offerKind, unsigned char accepted, unsigned int sessionID) {
    CMissionResponsePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_MISSIONRESPONSE, &typedPacket) != 0)
        return;
    typedPacket->m_OfferID = offerID;
    typedPacket->m_OfferKind = offerKind;
    typedPacket->m_Accepted = accepted;
    PushToServer(typedPacket);
}

void IServerImpl::TradeResponse(const unsigned char* data, int size, unsigned int sessionID) {
    CTradeResponsePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_TRADERESPONSE, &typedPacket) != 0)
        return;
    typedPacket->CopyData(data, (unsigned int)size);
    PushToServer(typedPacket);
}

void IServerImpl::GFGoodBuy(const GFGoodBuyInfo& info, unsigned int sessionID) {
    CGFGoodBuyPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_GFGOODBUY, &typedPacket) != 0)
        return;
    typedPacket->Field_0x00 = info.baseID;
    typedPacket->Field_0x04 = info.null04;
    typedPacket->Field_0x08 = info.goodID;
    typedPacket->Field_0x0c = info.count;
    PushToServer(typedPacket);
}

void IServerImpl::GFGoodSell(const GFGoodSellInfo& info, unsigned int sessionID) {
    CGFGoodSellPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_GFGOODSELL, &typedPacket) != 0)
        return;
    typedPacket->Field_0x00 = info.baseID;
    typedPacket->Field_0x04 = info.goodID;
    typedPacket->Field_0x08 = info.count;
    PushToServer(typedPacket);
}

void IServerImpl::SystemSwitchOutComplete(unsigned int shipObjectID, unsigned int sessionID) {
    CSystemSwitchOutCompletePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE, &typedPacket) != 0)
        return;
    typedPacket->m_Value = shipObjectID;
    PushToServer(typedPacket);
}

void IServerImpl::PlayerLaunch(unsigned int shipID, unsigned int sessionID) {
    CRequestLaunchPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUESTLAUNCH, &typedPacket) != 0)
        return;
    typedPacket->m_Value = shipID;
    PushToServer(typedPacket);
}

void IServerImpl::LaunchComplete(unsigned int baseObjID, unsigned int objectID) {
    CLaunchCompletePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_LAUNCHCOMPLETE, &typedPacket) != 0)
        return;
    typedPacket->Field_0x00 = baseObjID;
    typedPacket->Field_0x04 = objectID;
    PushToServer(typedPacket);
}

void IServerImpl::JumpInComplete(unsigned int systemID, unsigned int objectID) {
    CJumpInCompletePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_JUMPINCOMPLETE, &typedPacket) != 0)
        return;
    typedPacket->Field_0x00 = systemID;
    typedPacket->Field_0x04 = objectID;
    PushToServer(typedPacket);
}

void IServerImpl::Hail(unsigned int objectID, unsigned int targetID, unsigned int systemID) {
    CHailPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_HAIL, &typedPacket) != 0)
        return;
    typedPacket->Field_0x00 = objectID;
    typedPacket->Field_0x04 = targetID;
    typedPacket->Field_0x08 = systemID;
    PushToServer(typedPacket);
}

void IServerImpl::SPObjUpdate(const SPObjUpdateInfo& info, unsigned int sessionID) {
    CUpdateObjectPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_UPDATEOBJECT, &typedPacket) != 0)
        return;
    // 06bd7fc6: the timestamp is narrowed before any packet payload store.
    const float narrowedTime = (float)info.timestamp;
    typedPacket->m_State = info.state;
    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_Position = info.position;
    typedPacket->m_Orientation = info.orientation;
    std::memcpy(&typedPacket->m_UpdateTime, &narrowedTime, sizeof(narrowedTime));
    std::memcpy(&typedPacket->m_Throttle, &info.throttleBits, sizeof(info.throttleBits));
    PushToServer(typedPacket);
}

void IServerImpl::SPMunitionCollision(const SPMunitionCollisionInfo& info, unsigned int sessionID) {
    CMunitionCollisionPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_MUNCOLLISION, &typedPacket) != 0)
        return;
    typedPacket->m_ProjectileArchID = info.projectileArchID;
    typedPacket->m_AttackerID = info.attackerID;
    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_SubObjID = info.subObjID;
    std::memcpy(&typedPacket->m_HitPosition.x, &info.hitPosX, sizeof(typedPacket->m_HitPosition.x));
    std::memcpy(&typedPacket->m_HitPosition.y, &info.hitPosY, sizeof(typedPacket->m_HitPosition.y));
    std::memcpy(&typedPacket->m_HitPosition.z, &info.hitPosZ, sizeof(typedPacket->m_HitPosition.z));
    PushToServer(typedPacket);
}

void IServerImpl::SPBadLandsObjCollision(const SPBadLandsObjCollisionInfo& info, unsigned int sessionID) {
    CBadlandsObjectCollisionPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_BADLANDSOBJCOLLISION, &typedPacket) != 0)
        return;
    typedPacket->m_BadLandsObjID = info.badLandsObjID;
    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_SubObjID = info.subObjID;
    PushToServer(typedPacket);
}

void IServerImpl::SPObjCollision(const SPObjCollisionInfo& info, unsigned int sessionID) {
    CObjectCollisionPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_OBJCOLLISION, &typedPacket) != 0)
        return;
    typedPacket->m_TargetObjectID = info.targetObjectID;
    typedPacket->m_TargetSubObjID = info.targetSubObjID;
    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_SubObjID = info.subObjID;
    std::memcpy(&typedPacket->m_Damage, &info.damageBits, sizeof(typedPacket->m_Damage));
    PushToServer(typedPacket);
}

void IServerImpl::SPRequestUseItem(const SPUseItem& info, unsigned int sessionID) {
    CRequestUseItemPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUEST_USE_ITEM, &typedPacket) != 0)
        return;
    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_ItemID = info.itemID;
    typedPacket->m_Count = info.count;
    PushToServer(typedPacket);
}

void IServerImpl::SPRequestInvincibility(unsigned int shipID, unsigned char invincible, InvincibilityReason reason, unsigned int sessionID) {
    CRequestInvincibilityPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQINVINCIBILITY, &typedPacket) != 0)
        return;
    typedPacket->m_ShipID = shipID;
    typedPacket->m_Reason = (unsigned char)reason;
    typedPacket->m_Invincible = invincible;
    PushToServer(typedPacket);
}

void IServerImpl::SaveGame(const CharacterID& charID, const wchar_t* description, unsigned int sessionID) {
    CSaveGamePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_SAVEGAME, &typedPacket) != 0)
        return;
    typedPacket->m_CharacterID = charID;
    const unsigned int descriptionCount = (unsigned int)std::wcslen(description) + 1;
    typedPacket->CopyDescription(description, descriptionCount);
    PushToServer(typedPacket);
}

void IServerImpl::MissionSaveB(unsigned int sessionID, unsigned long missionID) {
    CMissionSaveBPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_MISSIONSAVEB, &typedPacket) != 0)
        return;
    typedPacket->m_Value = missionID;
    PushToServer(typedPacket);
}

void IServerImpl::RequestEvent(int eventType, unsigned int objectID, unsigned int targetID, unsigned int secondID, unsigned long flag, unsigned int sessionID) {
    CRequestEventPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUEST_EVENT, &typedPacket) != 0)
        return;
    typedPacket->m_EventType = (unsigned char)eventType;
    typedPacket->m_ShipID = objectID;
    typedPacket->m_TargetID = targetID;
    typedPacket->m_SecondID = secondID;
    typedPacket->m_Flag = (unsigned char)flag;
    PushToServer(typedPacket);
}

void IServerImpl::RequestCancel(int eventType, unsigned int objectID, unsigned int targetID, unsigned long arg3, unsigned int sessionID) {
    CRequestCancelPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUEST_CANCEL, &typedPacket) != 0)
        return;
    typedPacket->m_EventType = (unsigned char)eventType;
    typedPacket->m_ShipID = objectID;
    typedPacket->m_TargetID = targetID;
    typedPacket->Field_0x0c = (unsigned char)arg3;
    PushToServer(typedPacket);
}

void IServerImpl::MineAsteroid(unsigned int systemID, const Vector& position, unsigned int lootID, unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID) {
    CMineAsteroidPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_MINEASTEROID, &typedPacket) != 0)
        return;
    typedPacket->m_SystemID = systemID;
    std::memcpy(&typedPacket->m_Position.x, &position.x, sizeof(typedPacket->m_Position.x));
    std::memcpy(&typedPacket->m_Position.y, &position.y, sizeof(typedPacket->m_Position.y));
    std::memcpy(&typedPacket->m_Position.z, &position.z, sizeof(typedPacket->m_Position.z));
    typedPacket->m_LootID = lootID;
    typedPacket->m_SecondaryLoot = secondaryLoot;
    typedPacket->m_Quantity = quantity;
    PushToServer(typedPacket);
}

void IServerImpl::CommComplete(unsigned int senderID, unsigned int receiverID, unsigned int msgID, CommResult result) {
    CCommCompletePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_COMMCOMPLETE, &typedPacket) != 0)
        return;
    typedPacket->Field_0x00 = senderID;
    typedPacket->Field_0x04 = receiverID;
    typedPacket->Field_0x08 = msgID;
    typedPacket->Field_0x0c = (unsigned int)result;
    PushToServer(typedPacket);
}

void IServerImpl::RequestCreateShip(unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUESTCREATESHIP, &packet) == 0) {
        PushToServer(packet);
    }
}

void IServerImpl::SPScanCargo(const unsigned int& scannerID, const unsigned int& targetID, unsigned int sessionID) {
    CCargoScanPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_CARGOSCAN, &typedPacket) != 0)
        return;
    typedPacket->Field_0x00 = scannerID;
    typedPacket->Field_0x04 = targetID;
    PushToServer(typedPacket);
}

void IServerImpl::SetManeuver(unsigned int sessionID, const SetManeuverInfo& info) {
    CSetManeuverPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_SETMANEUVER, &typedPacket) != 0)
        return;
    typedPacket->m_ShipFrom = info.shipFrom;
    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_Flag = info.flag;
    PushToServer(typedPacket);
}

void IServerImpl::InterfaceItemUsed(unsigned int sessionID, unsigned int itemID) {
    CInterfaceItemUsedPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_INTERFACEITEMUSED, &typedPacket) != 0)
        return;
    typedPacket->m_Value = itemID;
    PushToServer(typedPacket);
}

void IServerImpl::AbortMission(unsigned int sessionID, unsigned int missionID) {
    CAbortMissionPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_ABORT_MISSION, &typedPacket) != 0)
        return;
    typedPacket->m_Value = missionID;
    PushToServer(typedPacket);
}

void IServerImpl::RTCDone(unsigned int sessionID, unsigned int rtcID) {
    CRTCDonePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_RTCDONE, &typedPacket) != 0)
        return;
    typedPacket->m_Value = rtcID;
    PushToServer(typedPacket);
}

void IServerImpl::SetWeaponGroup(unsigned int sessionID, unsigned char* data, int size) {
    CSetWeaponGroupPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SET_WEAPON_GROUP, &typedPacket) != 0)
        return;
    typedPacket->BorrowData(data, (unsigned int)size);
    PushToServer(typedPacket);
}

void IServerImpl::SetVisitedState(unsigned int sessionID, unsigned char* data, int size) {
    CSetVisitedStatePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SET_VISITED_STATE, &typedPacket) != 0)
        return;
    typedPacket->CopyDataIfNull(data, (unsigned int)size);
    PushToServer(typedPacket);
}

void IServerImpl::RequestBestPath(unsigned int sessionID, unsigned char* data, int size) {
    CRequestBestPathPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_REQUEST_BEST_PATH, &typedPacket) != 0)
        return;
    typedPacket->CopyDataIfNull(data, (unsigned int)size);
    PushToServer(typedPacket);
}

void IServerImpl::RequestPlayerStats(unsigned int sessionID, unsigned char* data, int size) {
    CRequestPlayerStatsPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_REQUEST_PLAYER_STATS, &typedPacket) != 0)
        return;
    typedPacket->CopyDataIfNull(data, (unsigned int)size);
    PushToServer(typedPacket);
}

void IServerImpl::PopUpDialog(unsigned int sessionID, unsigned int buttons) {
    CPopUpDialogPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_POP_UP_DIALOG, &typedPacket) != 0)
        return;
    typedPacket->m_Buttons = buttons;
    PushToServer(typedPacket);
}

void IServerImpl::RequestGroupPositions(unsigned int sessionID, unsigned char* data, int size) {
    CRequestGroupPositionsPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS, &typedPacket) != 0)
        return;
    typedPacket->CopyDataIfNull(data, (unsigned int)size);
    PushToServer(typedPacket);
}

void IServerImpl::SetMissionLog(unsigned int sessionID, unsigned char* data, int size) {
    CSetMissionLogPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SET_MISSION_LOG, &typedPacket) != 0)
        return;
    typedPacket->CopyDataIfNull(data, (unsigned int)size);
    PushToServer(typedPacket);
}

void IServerImpl::SetInterfaceState(unsigned int sessionID, unsigned char* data, int size) {
    CSetInterfaceStatePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SET_INTERFACE_STATE, &typedPacket) != 0)
        return;
    typedPacket->CopyDataIfNull(data, (unsigned int)size);
    PushToServer(typedPacket);
}

void IServerImpl::RequestRankLevel(unsigned int sessionID, unsigned char* data, int size) {
    CRequestRankLevelPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_REQUEST_RANK_LEVEL, &typedPacket) != 0)
        return;
    typedPacket->CopyDataIfNull(data, (unsigned int)size);
    PushToServer(typedPacket);
}

void IServerImpl::InitiateTrade(unsigned int sessionID, unsigned int targetSessionID) {
    CPlayerTradePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &typedPacket) != 0)
        return;
    typedPacket->m_Action = PLAYER_TRADE_INITIATE_TRADE;
    typedPacket->m_TargetPlayer = targetSessionID;
    PushToServer(typedPacket);
}

void IServerImpl::TerminateTrade(unsigned int sessionID, int reason) {
    CPlayerTradePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &typedPacket) != 0)
        return;
    typedPacket->m_Action = PLAYER_TRADE_TERMINATE_TRADE;
    typedPacket->m_Reason = reason;
    PushToServer(typedPacket);
}

void IServerImpl::AcceptTrade(unsigned int sessionID, bool accepted) {
    CPlayerTradePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &typedPacket) != 0)
        return;
    typedPacket->m_Action = PLAYER_TRADE_ACCEPT_TRADE;
    typedPacket->m_Accepted = (unsigned char)accepted;
    PushToServer(typedPacket);
}

void IServerImpl::SetTradeMoney(unsigned int sessionID, unsigned long money) {
    CPlayerTradePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &typedPacket) != 0)
        return;
    typedPacket->m_Action = PLAYER_TRADE_SET_TRADE_MONEY;
    typedPacket->m_Money = (int)money;
    PushToServer(typedPacket);
}

void IServerImpl::AddTradeEquip(unsigned int sessionID, const EquipDesc& equip) {
    CPlayerTradePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &typedPacket) != 0)
        return;
    typedPacket->m_Action = PLAYER_TRADE_ADD_TRADE_EQUIP;
    typedPacket->m_EquipArchID = equip.GetArchID();
    typedPacket->m_EquipCount = equip.GetCount();
    typedPacket->m_EquipHealth = equip.m_Health;
    typedPacket->m_EquipID = equip.GetID();
    PushToServer(typedPacket);
}

void IServerImpl::DelTradeEquip(unsigned int sessionID, const EquipDesc& equip) {
    CPlayerTradePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &typedPacket) != 0)
        return;
    typedPacket->m_Action = PLAYER_TRADE_DEL_TRADE_EQUIP;
    typedPacket->m_EquipArchID = equip.GetArchID();
    typedPacket->m_EquipCount = equip.GetCount();
    typedPacket->m_EquipID = equip.GetID();
    PushToServer(typedPacket);
}

void IServerImpl::RequestTrade(unsigned int sessionID, unsigned int targetSessionID) {
    CPlayerTradePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &typedPacket) != 0)
        return;
    typedPacket->m_Action = PLAYER_TRADE_REQUEST_TRADE;
    typedPacket->m_TargetPlayer = targetSessionID;
    PushToServer(typedPacket);
}

void IServerImpl::StopTradeRequest(unsigned int sessionID) {
    CPlayerTradePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &typedPacket) != 0)
        return;
    typedPacket->m_Action = PLAYER_TRADE_STOP_TRADE_REQUEST;
    typedPacket->m_TargetPlayer = sessionID;
    PushToServer(typedPacket);
}

void IServerImpl::ReqDifficultyScale(float scale, unsigned int sessionID) {
    CRequestDifficultyScalePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQDIFFICULTYSCALE, &typedPacket) != 0)
        return;
    typedPacket->m_Value = scale;
    PushToServer(typedPacket);
}

unsigned int IServerImpl::GetServerID() {
    return 0;
}

const char* IServerImpl::GetServerSig() {
    return "";
}

void IServerImpl::DumpPacketStats(const char* name) {
    RPCGetRemotePacketFactory()->DumpStats(name);
}

void IServerImpl::Dock(const unsigned int& baseID, const unsigned int& sessionID) {
    CDockPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_DOCK, &typedPacket) != 0)
        return;
    typedPacket->m_Value = baseID;
    PushToServer(typedPacket);
}

void IServerImpl::PushToServer(CDAPacket* packet) {
    return;
}

// 06bd9040. Retail: senderID is never stored, only targetID (+0x20).
void IServerImpl::SubmitChat(ChatID senderID, unsigned long size, const void* msgData, ChatID targetID, int systemID) {
    CChatMsgPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_CHATMSG, &typedPacket) != 0)
        return;
    if (msgData == nullptr || size == 0) {
        typedPacket->m_DataSize = 0;
        typedPacket->m_Data = nullptr;
    } else {
        typedPacket->m_DataSize = size;
        typedPacket->m_Data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
        std::memcpy(typedPacket->m_Data, msgData, size);
    }
    typedPacket->m_TargetID = targetID.m_ID;
    PushToServer(typedPacket);
}

