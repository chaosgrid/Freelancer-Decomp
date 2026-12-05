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
    CFireWeaponPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_FIREWEAPON, &packet) != 0)
        return;
    packet->SetInfo(info);
    PushToServer(packet);
}

void IServerImpl::ActivateEquip(unsigned int playerID, const ActivateEquipInfo& info) {
    CActivateEquipPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_ACTIVATEEQUIP, &packet) != 0)
        return;
    packet->SetInfo(info);
    PushToServer(packet);
}

void IServerImpl::ActivateCruise(unsigned int playerID, const ActivateCruiseInfo& info) {
    CActivateCruisePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_ACTIVATECRUISE, &packet) != 0)
        return;
    packet->SetInfo(info);
    PushToServer(packet);
}

void IServerImpl::ActivateThrusters(unsigned int playerID, const ActivateThrustersInfo& info) {
    CActivateThrustersPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_ACTIVATETHRUSTERS, &packet) != 0)
        return;
    packet->SetInfo(info);
    PushToServer(packet);
}

void IServerImpl::SetTarget(unsigned int playerID, const SetTargetInfo& info) {
    CSetTargetPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SETTARGET, &packet) != 0)
        return;
    packet->SetInfo(info);
    PushToServer(packet);
}

void IServerImpl::TractorObjects(unsigned int playerID, const TractorObjectsInfo& info) {
    CTractorObjectsPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_TRACTOROBJECTS, &packet) != 0)
        return;
    packet->SetInfo(info);
    PushToServer(packet);
}

void IServerImpl::GoTradelane(unsigned int playerID, const GoTradelaneInfo& info) {
    CGoTradeLanePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_GOTRADELANE, &packet) != 0)
        return;
    packet->SetInfo(info);
    PushToServer(packet);
}

void IServerImpl::StopTradelane(unsigned int sessionID, unsigned int shipID, unsigned int tradelaneRing1, unsigned int tradelaneRing2) {
    CStopTradeLanePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_STOPTRADELANE, &packet) != 0)
        return;
    packet->m_ShipID = shipID;
    packet->m_TradeLaneRing1 = tradelaneRing1;
    packet->m_TradeLaneRing2 = tradelaneRing2;
    PushToServer(packet);
}

void IServerImpl::JettisonCargo(unsigned int playerID, const JettisonCargoInfo& info) {
    CJettisonCargoPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_JETTISONCARGO, &packet) != 0)
        return;
    packet->SetInfo(info);
    PushToServer(packet);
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
    CClientLoginPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_LOGIN, &packet) != 0)
        return;
    std::wcscpy(packet->m_AccountName, info.accountName);
    std::wcscpy(packet->m_Password, info.password);
    packet->m_CreateFlag = (unsigned char)info.createFlag;
    PushToServer(packet);
}

void IServerImpl::CharacterInfoReq(unsigned int sessionID, bool sendEmpty) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUESTCHARINFO, &packet) == 0) {
        PushToServer(packet);
    }
}

void IServerImpl::CharacterSelect(const CharacterID& charID, unsigned int sessionID) {
    CSelectCharacterPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_SELECTCHARACTER, &packet) != 0)
        return;
    packet->m_CharacterID = charID;
    PushToServer(packet);
}

void IServerImpl::NewCharacterInfoReq(unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUESTNEWCHARINFO, &packet) == 0) {
        PushToServer(packet);
    }
}

void IServerImpl::CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID) {
    CCreateNewCharacterPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_CREATENEWCHAR, &packet) != 0)
        return;
    wchar_t name[64];
    std::wcsncpy(name, info.name, 64);
    const unsigned int factionID = info.factionID;
    const unsigned int baseID = info.baseID;
    const unsigned int packageID = info.packageID;
    const unsigned int pilotID = info.pilotID;
    name[63] = L'\0';
    memcpy(packet->m_Name, name, sizeof(name));
    packet->m_FactionID = factionID;
    packet->m_BaseID = baseID;
    packet->m_PackageID = packageID;
    packet->m_PilotID = pilotID;
    PushToServer(packet);
}

void IServerImpl::DestroyCharacter(const CharacterID& charID, unsigned int sessionID) {
    CDestroyCharacterPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_DESTROYCHAR, &packet) != 0)
        return;
    packet->m_CharacterID = charID;
    PushToServer(packet);
}

void IServerImpl::CharacterSkipAutosave(unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_SKIP_AUTOSAVE, &packet) == 0) {
        PushToServer(packet);
    }
}

void IServerImpl::ReqShipArch(unsigned int archID, unsigned int sessionID) {
    CRequestShipArchPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQSHIPARCH, &packet) != 0)
        return;
    packet->m_Value = archID;
    PushToServer(packet);
}

void IServerImpl::ReqHullStatus(float hullStatus, unsigned int sessionID) {
    CRequestHullStatusPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQHULLSTATUS, &packet) != 0)
        return;
    packet->m_Value = hullStatus;
    PushToServer(packet);
}

void IServerImpl::ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, unsigned int sessionID) {
    CRequestCollisionGroupsPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQCOLLISIONGROUPS, &packet) != 0)
        return;
    packet->m_Groups = groups;
    PushToServer(packet);
}

void IServerImpl::ReqEquipment(const EquipDescList& equipment, unsigned int sessionID) {
    CRequestEquipmentPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQEQUIPMENT, &packet) != 0)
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
    packet->AssignEquipment(records);
    PushToServer(packet);
}

void IServerImpl::ReqCargo(const EquipDescList& cargo, unsigned int sessionID) {
    CRequestCargoPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQCARGO, &packet) != 0)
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
    packet->AssignEquipment(records);
    PushToServer(packet);
}

void IServerImpl::ReqAddItem(unsigned int archID, const char* hardpoint, int count, float health, unsigned char mounted, unsigned int sessionID) {
    CRequestAddItemPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQADDITEM, &packet) != 0)
        return;
    // 06bd75bd: retail loads the float before both integer stores and stores it after them.
    packet->m_ArchID = archID;
    packet->m_Count = count;
    packet->m_Health = health;
    packet->m_Mounted = mounted;
    packet->CopyHardpoint(hardpoint, (unsigned int)(strlen(hardpoint) + 1));
    PushToServer(packet);
}

void IServerImpl::ReqRemoveItem(unsigned short equipID, int count, unsigned int sessionID) {
    CRequestRemoveItemPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQREMOVEITEM, &packet) != 0)
        return;
    packet->m_EquipID = equipID;
    packet->m_Count = count;
    PushToServer(packet);
}

void IServerImpl::ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health, unsigned char mounted, unsigned int sessionID) {
    CRequestModifyItemPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQMODIFYITEM, &packet) != 0)
        return;
    // 06bd768d: as in ReqAddItem; the unsigned short id is zero-extended.
    packet->m_EquipID = equipID;
    packet->m_Count = count;
    packet->m_Health = health;
    packet->m_Mounted = mounted;
    packet->CopyHardpoint(hardpoint, (unsigned int)(strlen(hardpoint) + 1));
    PushToServer(packet);
}

void IServerImpl::ReqSetCash(int cash, unsigned int sessionID) {
    CRequestSetCashPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQSETCASH, &packet) != 0)
        return;
    packet->m_Value = cash;
    PushToServer(packet);
}

void IServerImpl::ReqChangeCash(int delta, unsigned int sessionID) {
    CRequestChangeCashPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQCHANGECASH, &packet) != 0)
        return;
    packet->m_Value = delta;
    PushToServer(packet);
}

void IServerImpl::BaseEnter(unsigned int baseID, unsigned int sessionID) {
    CEnterBasePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_ENTERBASE, &packet) != 0)
        return;
    packet->m_Value = baseID;
    PushToServer(packet);
}

void IServerImpl::BaseExit(unsigned int baseID, unsigned int sessionID) {
    CExitBasePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_EXITBASE, &packet) != 0)
        return;
    packet->m_Value = baseID;
    PushToServer(packet);
}

void IServerImpl::LocationEnter(unsigned int locationID, unsigned int sessionID) {
    CEnterLocationPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_ENTERLOCATION, &packet) != 0)
        return;
    packet->m_Value = locationID;
    PushToServer(packet);
}

void IServerImpl::LocationExit(unsigned int locationID, unsigned int sessionID) {
    CExitLocationPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_EXITLOCATION, &packet) != 0)
        return;
    packet->m_Value = locationID;
    PushToServer(packet);
}

void IServerImpl::BaseInfoRequest(unsigned int baseID, unsigned int sessionID, bool full) {
    CRequestBaseInfoPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUESTBASEINFO, &packet) != 0)
        return;
    packet->m_ID = baseID;
    packet->m_Full = full;
    PushToServer(packet);
}

void IServerImpl::LocationInfoRequest(unsigned int locationID, unsigned int sessionID, bool full) {
    CRequestLocationInfoPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUESTLOCATIONINFO, &packet) != 0)
        return;
    packet->m_ID = locationID;
    packet->m_Full = full;
    PushToServer(packet);
}

void IServerImpl::GFObjSelect(unsigned int objectID, unsigned int sessionID) {
    CGFSelectObjectPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_GFSELECTOBJECT, &packet) != 0)
        return;
    packet->m_Value = objectID;
    PushToServer(packet);
}

void IServerImpl::GFGoodVaporized(const GFGoodVaporizedInfo& info, unsigned int sessionID) {
    CGFGoodVaporizedPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_GFGOODVAPORIZED, &packet) != 0)
        return;
    packet->Field_0x00 = info.Field_0x00;
    packet->Field_0x04 = info.Field_0x04;
    packet->Field_0x08 = info.Field_0x08;
    PushToServer(packet);
}

void IServerImpl::MissionResponse(unsigned int offerID, unsigned long offerKind, unsigned char accepted, unsigned int sessionID) {
    CMissionResponsePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_MISSIONRESPONSE, &packet) != 0)
        return;
    packet->m_OfferID = offerID;
    packet->m_OfferKind = offerKind;
    packet->m_Accepted = accepted;
    PushToServer(packet);
}

void IServerImpl::TradeResponse(const unsigned char* data, int size, unsigned int sessionID) {
    CTradeResponsePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_TRADERESPONSE, &packet) != 0)
        return;
    packet->CopyData(data, (unsigned int)size);
    PushToServer(packet);
}

void IServerImpl::GFGoodBuy(const GFGoodBuyInfo& info, unsigned int sessionID) {
    CGFGoodBuyPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_GFGOODBUY, &packet) != 0)
        return;
    packet->Field_0x00 = info.baseID;
    packet->Field_0x04 = info.null04;
    packet->Field_0x08 = info.goodID;
    packet->Field_0x0c = info.count;
    PushToServer(packet);
}

void IServerImpl::GFGoodSell(const GFGoodSellInfo& info, unsigned int sessionID) {
    CGFGoodSellPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_GFGOODSELL, &packet) != 0)
        return;
    packet->Field_0x00 = info.baseID;
    packet->Field_0x04 = info.goodID;
    packet->Field_0x08 = info.count;
    PushToServer(packet);
}

void IServerImpl::SystemSwitchOutComplete(unsigned int shipObjectID, unsigned int sessionID) {
    CSystemSwitchOutCompletePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE, &packet) != 0)
        return;
    packet->m_Value = shipObjectID;
    PushToServer(packet);
}

void IServerImpl::PlayerLaunch(unsigned int shipID, unsigned int sessionID) {
    CRequestLaunchPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUESTLAUNCH, &packet) != 0)
        return;
    packet->m_Value = shipID;
    PushToServer(packet);
}

void IServerImpl::LaunchComplete(unsigned int baseObjID, unsigned int objectID) {
    CLaunchCompletePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_LAUNCHCOMPLETE, &packet) != 0)
        return;
    packet->Field_0x00 = baseObjID;
    packet->Field_0x04 = objectID;
    PushToServer(packet);
}

void IServerImpl::JumpInComplete(unsigned int systemID, unsigned int objectID) {
    CJumpInCompletePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_JUMPINCOMPLETE, &packet) != 0)
        return;
    packet->Field_0x00 = systemID;
    packet->Field_0x04 = objectID;
    PushToServer(packet);
}

void IServerImpl::Hail(unsigned int objectID, unsigned int targetID, unsigned int systemID) {
    CHailPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_HAIL, &packet) != 0)
        return;
    packet->Field_0x00 = objectID;
    packet->Field_0x04 = targetID;
    packet->Field_0x08 = systemID;
    PushToServer(packet);
}

void IServerImpl::SPObjUpdate(const SPObjUpdateInfo& info, unsigned int sessionID) {
    CUpdateObjectPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_UPDATEOBJECT, &packet) != 0)
        return;
    // 06bd7fc6: the timestamp is narrowed before any packet payload store.
    const float narrowedTime = (float)info.timestamp;
    packet->m_State = info.state;
    packet->m_ObjectID = info.objectID;
    packet->m_Position = info.position;
    packet->m_Orientation = info.orientation;
    std::memcpy(&packet->m_UpdateTime, &narrowedTime, sizeof(narrowedTime));
    std::memcpy(&packet->m_Throttle, &info.throttleBits, sizeof(info.throttleBits));
    PushToServer(packet);
}

void IServerImpl::SPMunitionCollision(const SPMunitionCollisionInfo& info, unsigned int sessionID) {
    CMunitionCollisionPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_MUNCOLLISION, &packet) != 0)
        return;
    packet->m_ProjectileArchID = info.projectileArchID;
    packet->m_AttackerID = info.attackerID;
    packet->m_ObjectID = info.objectID;
    packet->m_SubObjID = info.subObjID;
    std::memcpy(&packet->m_HitPosition.x, &info.hitPosX, sizeof(packet->m_HitPosition.x));
    std::memcpy(&packet->m_HitPosition.y, &info.hitPosY, sizeof(packet->m_HitPosition.y));
    std::memcpy(&packet->m_HitPosition.z, &info.hitPosZ, sizeof(packet->m_HitPosition.z));
    PushToServer(packet);
}

void IServerImpl::SPBadLandsObjCollision(const SPBadLandsObjCollisionInfo& info, unsigned int sessionID) {
    CBadlandsObjectCollisionPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_BADLANDSOBJCOLLISION, &packet) != 0)
        return;
    packet->m_BadLandsObjID = info.badLandsObjID;
    packet->m_ObjectID = info.objectID;
    packet->m_SubObjID = info.subObjID;
    PushToServer(packet);
}

void IServerImpl::SPObjCollision(const SPObjCollisionInfo& info, unsigned int sessionID) {
    CObjectCollisionPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_OBJCOLLISION, &packet) != 0)
        return;
    packet->m_TargetObjectID = info.targetObjectID;
    packet->m_TargetSubObjID = info.targetSubObjID;
    packet->m_ObjectID = info.objectID;
    packet->m_SubObjID = info.subObjID;
    std::memcpy(&packet->m_Damage, &info.damageBits, sizeof(packet->m_Damage));
    PushToServer(packet);
}

void IServerImpl::SPRequestUseItem(const SPUseItem& info, unsigned int sessionID) {
    CRequestUseItemPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUEST_USE_ITEM, &packet) != 0)
        return;
    packet->m_ObjectID = info.objectID;
    packet->m_ItemID = info.itemID;
    packet->m_Count = info.count;
    PushToServer(packet);
}

void IServerImpl::SPRequestInvincibility(unsigned int shipID, unsigned char invincible, InvincibilityReason reason, unsigned int sessionID) {
    CRequestInvincibilityPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQINVINCIBILITY, &packet) != 0)
        return;
    packet->m_ShipID = shipID;
    packet->m_Reason = (unsigned char)reason;
    packet->m_Invincible = invincible;
    PushToServer(packet);
}

void IServerImpl::SaveGame(const CharacterID& charID, const wchar_t* description, unsigned int sessionID) {
    CSaveGamePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_SAVEGAME, &packet) != 0)
        return;
    packet->m_CharacterID = charID;
    const unsigned int descriptionCount = (unsigned int)std::wcslen(description) + 1;
    packet->CopyDescription(description, descriptionCount);
    PushToServer(packet);
}

void IServerImpl::MissionSaveB(unsigned int sessionID, unsigned long missionID) {
    CMissionSaveBPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_MISSIONSAVEB, &packet) != 0)
        return;
    packet->m_Value = missionID;
    PushToServer(packet);
}

void IServerImpl::RequestEvent(int eventType, unsigned int objectID, unsigned int targetID, unsigned int secondID, unsigned long flag, unsigned int sessionID) {
    CRequestEventPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUEST_EVENT, &packet) != 0)
        return;
    packet->m_EventType = (unsigned char)eventType;
    packet->m_ShipID = objectID;
    packet->m_TargetID = targetID;
    packet->m_SecondID = secondID;
    packet->m_Flag = (unsigned char)flag;
    PushToServer(packet);
}

void IServerImpl::RequestCancel(int eventType, unsigned int objectID, unsigned int targetID, unsigned long arg3, unsigned int sessionID) {
    CRequestCancelPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUEST_CANCEL, &packet) != 0)
        return;
    packet->m_EventType = (unsigned char)eventType;
    packet->m_ShipID = objectID;
    packet->m_TargetID = targetID;
    packet->Field_0x0c = (unsigned char)arg3;
    PushToServer(packet);
}

void IServerImpl::MineAsteroid(unsigned int systemID, const Vector& position, unsigned int lootID, unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID) {
    CMineAsteroidPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_MINEASTEROID, &packet) != 0)
        return;
    packet->m_SystemID = systemID;
    std::memcpy(&packet->m_Position.x, &position.x, sizeof(packet->m_Position.x));
    std::memcpy(&packet->m_Position.y, &position.y, sizeof(packet->m_Position.y));
    std::memcpy(&packet->m_Position.z, &position.z, sizeof(packet->m_Position.z));
    packet->m_LootID = lootID;
    packet->m_SecondaryLoot = secondaryLoot;
    packet->m_Quantity = quantity;
    PushToServer(packet);
}

void IServerImpl::CommComplete(unsigned int senderID, unsigned int receiverID, unsigned int msgID, CommResult result) {
    CCommCompletePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_COMMCOMPLETE, &packet) != 0)
        return;
    packet->Field_0x00 = senderID;
    packet->Field_0x04 = receiverID;
    packet->Field_0x08 = msgID;
    packet->Field_0x0c = (unsigned int)result;
    PushToServer(packet);
}

void IServerImpl::RequestCreateShip(unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUESTCREATESHIP, &packet) == 0) {
        PushToServer(packet);
    }
}

void IServerImpl::SPScanCargo(const unsigned int& scannerID, const unsigned int& targetID, unsigned int sessionID) {
    CCargoScanPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_CARGOSCAN, &packet) != 0)
        return;
    packet->Field_0x00 = scannerID;
    packet->Field_0x04 = targetID;
    PushToServer(packet);
}

void IServerImpl::SetManeuver(unsigned int sessionID, const SetManeuverInfo& info) {
    CSetManeuverPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_SETMANEUVER, &packet) != 0)
        return;
    packet->m_ShipFrom = info.shipFrom;
    packet->m_ObjectID = info.objectID;
    packet->m_Flag = info.flag;
    PushToServer(packet);
}

void IServerImpl::InterfaceItemUsed(unsigned int sessionID, unsigned int itemID) {
    CInterfaceItemUsedPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_INTERFACEITEMUSED, &packet) != 0)
        return;
    packet->m_Value = itemID;
    PushToServer(packet);
}

void IServerImpl::AbortMission(unsigned int sessionID, unsigned int missionID) {
    CAbortMissionPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_ABORT_MISSION, &packet) != 0)
        return;
    packet->m_Value = missionID;
    PushToServer(packet);
}

void IServerImpl::RTCDone(unsigned int sessionID, unsigned int rtcID) {
    CRTCDonePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_RTCDONE, &packet) != 0)
        return;
    packet->m_Value = rtcID;
    PushToServer(packet);
}

void IServerImpl::SetWeaponGroup(unsigned int sessionID, unsigned char* data, int size) {
    CSetWeaponGroupPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SET_WEAPON_GROUP, &packet) != 0)
        return;
    packet->BorrowData(data, (unsigned int)size);
    PushToServer(packet);
}

void IServerImpl::SetVisitedState(unsigned int sessionID, unsigned char* data, int size) {
    CSetVisitedStatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SET_VISITED_STATE, &packet) != 0)
        return;
    packet->CopyDataIfNull(data, (unsigned int)size);
    PushToServer(packet);
}

void IServerImpl::RequestBestPath(unsigned int sessionID, unsigned char* data, int size) {
    CRequestBestPathPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_REQUEST_BEST_PATH, &packet) != 0)
        return;
    packet->CopyDataIfNull(data, (unsigned int)size);
    PushToServer(packet);
}

void IServerImpl::RequestPlayerStats(unsigned int sessionID, unsigned char* data, int size) {
    CRequestPlayerStatsPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_REQUEST_PLAYER_STATS, &packet) != 0)
        return;
    packet->CopyDataIfNull(data, (unsigned int)size);
    PushToServer(packet);
}

void IServerImpl::PopUpDialog(unsigned int sessionID, unsigned int buttons) {
    CPopUpDialogPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_POP_UP_DIALOG, &packet) != 0)
        return;
    packet->m_Buttons = buttons;
    PushToServer(packet);
}

void IServerImpl::RequestGroupPositions(unsigned int sessionID, unsigned char* data, int size) {
    CRequestGroupPositionsPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS, &packet) != 0)
        return;
    packet->CopyDataIfNull(data, (unsigned int)size);
    PushToServer(packet);
}

void IServerImpl::SetMissionLog(unsigned int sessionID, unsigned char* data, int size) {
    CSetMissionLogPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SET_MISSION_LOG, &packet) != 0)
        return;
    packet->CopyDataIfNull(data, (unsigned int)size);
    PushToServer(packet);
}

void IServerImpl::SetInterfaceState(unsigned int sessionID, unsigned char* data, int size) {
    CSetInterfaceStatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SET_INTERFACE_STATE, &packet) != 0)
        return;
    packet->CopyDataIfNull(data, (unsigned int)size);
    PushToServer(packet);
}

void IServerImpl::RequestRankLevel(unsigned int sessionID, unsigned char* data, int size) {
    CRequestRankLevelPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_REQUEST_RANK_LEVEL, &packet) != 0)
        return;
    packet->CopyDataIfNull(data, (unsigned int)size);
    PushToServer(packet);
}

void IServerImpl::InitiateTrade(unsigned int sessionID, unsigned int targetSessionID) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;
    packet->m_Action = PLAYER_TRADE_INITIATE_TRADE;
    packet->m_TargetPlayer = targetSessionID;
    PushToServer(packet);
}

void IServerImpl::TerminateTrade(unsigned int sessionID, int reason) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;
    packet->m_Action = PLAYER_TRADE_TERMINATE_TRADE;
    packet->m_Reason = reason;
    PushToServer(packet);
}

void IServerImpl::AcceptTrade(unsigned int sessionID, bool accepted) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;
    packet->m_Action = PLAYER_TRADE_ACCEPT_TRADE;
    packet->m_Accepted = (unsigned char)accepted;
    PushToServer(packet);
}

void IServerImpl::SetTradeMoney(unsigned int sessionID, unsigned long money) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;
    packet->m_Action = PLAYER_TRADE_SET_TRADE_MONEY;
    packet->m_Money = (int)money;
    PushToServer(packet);
}

void IServerImpl::AddTradeEquip(unsigned int sessionID, const EquipDesc& equip) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;
    packet->m_Action = PLAYER_TRADE_ADD_TRADE_EQUIP;
    packet->m_EquipArchID = equip.GetArchID();
    packet->m_EquipCount = equip.GetCount();
    packet->m_EquipHealth = equip.m_Health;
    packet->m_EquipID = equip.GetID();
    PushToServer(packet);
}

void IServerImpl::DelTradeEquip(unsigned int sessionID, const EquipDesc& equip) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;
    packet->m_Action = PLAYER_TRADE_DEL_TRADE_EQUIP;
    packet->m_EquipArchID = equip.GetArchID();
    packet->m_EquipCount = equip.GetCount();
    packet->m_EquipID = equip.GetID();
    PushToServer(packet);
}

void IServerImpl::RequestTrade(unsigned int sessionID, unsigned int targetSessionID) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;
    packet->m_Action = PLAYER_TRADE_REQUEST_TRADE;
    packet->m_TargetPlayer = targetSessionID;
    PushToServer(packet);
}

void IServerImpl::StopTradeRequest(unsigned int sessionID) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;
    packet->m_Action = PLAYER_TRADE_STOP_TRADE_REQUEST;
    packet->m_TargetPlayer = sessionID;
    PushToServer(packet);
}

void IServerImpl::ReqDifficultyScale(float scale, unsigned int sessionID) {
    CRequestDifficultyScalePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQDIFFICULTYSCALE, &packet) != 0)
        return;
    packet->m_Value = scale;
    PushToServer(packet);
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
    CDockPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_DOCK, &packet) != 0)
        return;
    packet->m_Value = baseID;
    PushToServer(packet);
}

void IServerImpl::PushToServer(CDAPacket* packet) {
    return;
}

// 06bd9040. Retail: senderID is never stored, only targetID (+0x20).
void IServerImpl::SubmitChat(ChatID senderID, unsigned long size, const void* msgData, ChatID targetID, int systemID) {
    CChatMsgPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_CHATMSG, &packet) != 0)
        return;
    if (msgData == nullptr || size == 0) {
        packet->m_DataSize = 0;
        packet->m_Data = nullptr;
    } else {
        packet->m_DataSize = size;
        packet->m_Data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
        std::memcpy(packet->m_Data, msgData, size);
    }
    packet->m_TargetID = targetID.m_ID;
    PushToServer(packet);
}

