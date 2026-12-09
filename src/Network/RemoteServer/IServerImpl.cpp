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
    packet->ShipID = shipID;
    packet->TradeLaneRing1 = tradelaneRing1;
    packet->TradeLaneRing2 = tradelaneRing2;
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
    std::wcscpy(packet->AccountName, info.AccountName);
    std::wcscpy(packet->Password, info.Password);
    packet->CreateFlag = (unsigned char)info.CreateFlag;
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
    packet->CharID = charID;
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
    std::wcsncpy(name, info.Name, 64);
    const unsigned int factionID = info.FactionID;
    const unsigned int baseID = info.BaseID;
    const unsigned int packageID = info.PackageID;
    const unsigned int pilotID = info.PilotID;
    name[63] = L'\0';
    memcpy(packet->Name, name, sizeof(name));
    packet->FactionID = factionID;
    packet->BaseID = baseID;
    packet->PackageID = packageID;
    packet->PilotID = pilotID;
    PushToServer(packet);
}

void IServerImpl::DestroyCharacter(const CharacterID& charID, unsigned int sessionID) {
    CDestroyCharacterPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_DESTROYCHAR, &packet) != 0)
        return;
    packet->CharID = charID;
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
    packet->Value = archID;
    PushToServer(packet);
}

void IServerImpl::ReqHullStatus(float hullStatus, unsigned int sessionID) {
    CRequestHullStatusPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQHULLSTATUS, &packet) != 0)
        return;
    packet->Value = hullStatus;
    PushToServer(packet);
}

void IServerImpl::ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, unsigned int sessionID) {
    CRequestCollisionGroupsPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQCOLLISIONGROUPS, &packet) != 0)
        return;
    packet->Groups = groups;
    PushToServer(packet);
}

void IServerImpl::ReqEquipment(const EquipDescList& equipment, unsigned int sessionID) {
    CRequestEquipmentPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQEQUIPMENT, &packet) != 0)
        return;
    RPCServerEquipHandle records;
    const std::list<EquipDesc>::const_iterator end = equipment.end();
    for (std::list<EquipDesc>::const_iterator it = equipment.begin(); it != end; ++it) {
        const EquipDesc& desc = *it;
        // The null test only skips the zero stores; a failed allocation is written through,
        // as in retail (06bd736a).
        RPCEquipWireRecord* record = static_cast<RPCEquipWireRecord*>(
            ::operator new(sizeof(RPCEquipWireRecord), std::nothrow));
        if (record != nullptr) {
            record->ArchID = 0;
            record->Count = 0;
            record->Health = 0.0f;
            record->ID = 0;
            record->Equipped = 0;
            record->Mission = 0;
            record->HardpointSize = 0;
            record->Hardpoint = nullptr;
        }
        record->ArchID = desc.ArchID;
        record->Count = desc.Count;
        std::memcpy(&record->Health, &desc.Health, sizeof(record->Health));
        record->ID = desc.ID;
        record->Equipped = desc.Equipped;
        if (!desc.IsInternal()) {
            const unsigned int length = (unsigned int)std::strlen(desc.Hardpoint.Value) + 1;
            record->HardpointSize = (unsigned short)length;
            record->Hardpoint = static_cast<char*>(
                ::operator new(record->HardpointSize, std::nothrow));
            std::strcpy(record->Hardpoint, desc.Hardpoint.Value);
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
    const std::list<EquipDesc>::const_iterator end = cargo.end();
    for (std::list<EquipDesc>::const_iterator it = cargo.begin(); it != end; ++it) {
        const EquipDesc& desc = *it;
        // The null test only skips the zero stores; a failed allocation is written through,
        // as in retail (06bd74ba).
        RPCEquipWireRecord* record = static_cast<RPCEquipWireRecord*>(
            ::operator new(sizeof(RPCEquipWireRecord), std::nothrow));
        if (record != nullptr) {
            record->ArchID = 0;
            record->Count = 0;
            record->Health = 0.0f;
            record->ID = 0;
            record->Equipped = 0;
            record->Mission = 0;
            record->HardpointSize = 0;
            record->Hardpoint = nullptr;
        }
        record->ArchID = desc.ArchID;
        record->Count = desc.Count;
        std::memcpy(&record->Health, &desc.Health, sizeof(record->Health));
        record->ID = desc.ID;
        record->Equipped = desc.Equipped;
        if (!desc.IsInternal()) {
            const unsigned int length = (unsigned int)std::strlen(desc.Hardpoint.Value) + 1;
            record->HardpointSize = (unsigned short)length;
            record->Hardpoint = static_cast<char*>(
                ::operator new(record->HardpointSize, std::nothrow));
            std::strcpy(record->Hardpoint, desc.Hardpoint.Value);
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
    packet->ArchID = archID;
    packet->Count = count;
    packet->Health = health;
    packet->Mounted = mounted;
    packet->CopyHardpoint(hardpoint, (unsigned int)(strlen(hardpoint) + 1));
    PushToServer(packet);
}

void IServerImpl::ReqRemoveItem(unsigned short equipID, int count, unsigned int sessionID) {
    CRequestRemoveItemPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQREMOVEITEM, &packet) != 0)
        return;
    packet->EquipID = equipID;
    packet->Count = count;
    PushToServer(packet);
}

void IServerImpl::ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health, unsigned char mounted, unsigned int sessionID) {
    CRequestModifyItemPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQMODIFYITEM, &packet) != 0)
        return;
    // 06bd768d: as in ReqAddItem; the unsigned short id is zero-extended.
    packet->EquipID = equipID;
    packet->Count = count;
    packet->Health = health;
    packet->Mounted = mounted;
    packet->CopyHardpoint(hardpoint, (unsigned int)(strlen(hardpoint) + 1));
    PushToServer(packet);
}

void IServerImpl::ReqSetCash(int cash, unsigned int sessionID) {
    CRequestSetCashPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQSETCASH, &packet) != 0)
        return;
    packet->Value = cash;
    PushToServer(packet);
}

void IServerImpl::ReqChangeCash(int delta, unsigned int sessionID) {
    CRequestChangeCashPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQCHANGECASH, &packet) != 0)
        return;
    packet->Value = delta;
    PushToServer(packet);
}

void IServerImpl::BaseEnter(unsigned int baseID, unsigned int sessionID) {
    CEnterBasePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_ENTERBASE, &packet) != 0)
        return;
    packet->Value = baseID;
    PushToServer(packet);
}

void IServerImpl::BaseExit(unsigned int baseID, unsigned int sessionID) {
    CExitBasePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_EXITBASE, &packet) != 0)
        return;
    packet->Value = baseID;
    PushToServer(packet);
}

void IServerImpl::LocationEnter(unsigned int locationID, unsigned int sessionID) {
    CEnterLocationPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_ENTERLOCATION, &packet) != 0)
        return;
    packet->Value = locationID;
    PushToServer(packet);
}

void IServerImpl::LocationExit(unsigned int locationID, unsigned int sessionID) {
    CExitLocationPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_EXITLOCATION, &packet) != 0)
        return;
    packet->Value = locationID;
    PushToServer(packet);
}

void IServerImpl::BaseInfoRequest(unsigned int baseID, unsigned int sessionID, bool full) {
    CRequestBaseInfoPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUESTBASEINFO, &packet) != 0)
        return;
    packet->ID = baseID;
    packet->Full = full;
    PushToServer(packet);
}

void IServerImpl::LocationInfoRequest(unsigned int locationID, unsigned int sessionID, bool full) {
    CRequestLocationInfoPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUESTLOCATIONINFO, &packet) != 0)
        return;
    packet->ID = locationID;
    packet->Full = full;
    PushToServer(packet);
}

void IServerImpl::GFObjSelect(unsigned int objectID, unsigned int sessionID) {
    CGFSelectObjectPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_GFSELECTOBJECT, &packet) != 0)
        return;
    packet->Value = objectID;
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
    packet->OfferID = offerID;
    packet->OfferKind = offerKind;
    packet->Accepted = accepted;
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
    packet->Field_0x00 = info.BaseID;
    packet->Field_0x04 = info.Null04;
    packet->Field_0x08 = info.GoodID;
    packet->Field_0x0c = info.Count;
    PushToServer(packet);
}

void IServerImpl::GFGoodSell(const GFGoodSellInfo& info, unsigned int sessionID) {
    CGFGoodSellPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_GFGOODSELL, &packet) != 0)
        return;
    packet->Field_0x00 = info.BaseID;
    packet->Field_0x04 = info.GoodID;
    packet->Field_0x08 = info.Count;
    PushToServer(packet);
}

void IServerImpl::SystemSwitchOutComplete(unsigned int shipObjectID, unsigned int sessionID) {
    CSystemSwitchOutCompletePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE, &packet) != 0)
        return;
    packet->Value = shipObjectID;
    PushToServer(packet);
}

void IServerImpl::PlayerLaunch(unsigned int shipID, unsigned int sessionID) {
    CRequestLaunchPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUESTLAUNCH, &packet) != 0)
        return;
    packet->Value = shipID;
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
    const float narrowedTime = (float)info.Timestamp;
    packet->State = info.State;
    packet->ObjectID = info.ObjectID;
    packet->Position = info.Position;
    packet->Orientation = info.Orientation;
    std::memcpy(&packet->UpdateTime, &narrowedTime, sizeof(narrowedTime));
    std::memcpy(&packet->Throttle, &info.ThrottleBits, sizeof(info.ThrottleBits));
    PushToServer(packet);
}

void IServerImpl::SPMunitionCollision(const SPMunitionCollisionInfo& info, unsigned int sessionID) {
    CMunitionCollisionPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_MUNCOLLISION, &packet) != 0)
        return;
    packet->ProjectileArchID = info.ProjectileArchID;
    packet->AttackerID = info.AttackerID;
    packet->ObjectID = info.ObjectID;
    packet->SubObjID = info.SubObjID;
    std::memcpy(&packet->HitPosition.x, &info.HitPosX, sizeof(packet->HitPosition.x));
    std::memcpy(&packet->HitPosition.y, &info.HitPosY, sizeof(packet->HitPosition.y));
    std::memcpy(&packet->HitPosition.z, &info.HitPosZ, sizeof(packet->HitPosition.z));
    PushToServer(packet);
}

void IServerImpl::SPBadLandsObjCollision(const SPBadLandsObjCollisionInfo& info, unsigned int sessionID) {
    CBadlandsObjectCollisionPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_BADLANDSOBJCOLLISION, &packet) != 0)
        return;
    packet->BadLandsObjID = info.BadLandsObjID;
    packet->ObjectID = info.ObjectID;
    packet->SubObjID = info.SubObjID;
    PushToServer(packet);
}

void IServerImpl::SPObjCollision(const SPObjCollisionInfo& info, unsigned int sessionID) {
    CObjectCollisionPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_OBJCOLLISION, &packet) != 0)
        return;
    packet->TargetObjectID = info.SourceID;
    packet->TargetSubObjID = info.SourceSubObjID;
    packet->ObjectID = info.TargetID;
    packet->SubObjID = info.TargetSubObjID;
    std::memcpy(&packet->Damage, &info.DamageBits, sizeof(packet->Damage));
    PushToServer(packet);
}

void IServerImpl::SPRequestUseItem(const SPUseItem& info, unsigned int sessionID) {
    CRequestUseItemPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUEST_USE_ITEM, &packet) != 0)
        return;
    packet->ObjectID = info.ObjectID;
    packet->ItemID = info.ItemID;
    packet->Count = info.Count;
    PushToServer(packet);
}

void IServerImpl::SPRequestInvincibility(unsigned int shipID, unsigned char invincible, InvincibilityReason reason, unsigned int sessionID) {
    CRequestInvincibilityPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQINVINCIBILITY, &packet) != 0)
        return;
    packet->ShipID = shipID;
    packet->Reason = (unsigned char)reason;
    packet->Invincible = invincible;
    PushToServer(packet);
}

void IServerImpl::SaveGame(const CharacterID& charID, const wchar_t* description, unsigned int sessionID) {
    CSaveGamePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_SAVEGAME, &packet) != 0)
        return;
    packet->CharID = charID;
    const unsigned int descriptionCount = (unsigned int)std::wcslen(description) + 1;
    packet->CopyDescription(description, descriptionCount);
    PushToServer(packet);
}

void IServerImpl::MissionSaveB(unsigned int sessionID, unsigned long missionID) {
    CMissionSaveBPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_MISSIONSAVEB, &packet) != 0)
        return;
    packet->Value = missionID;
    PushToServer(packet);
}

void IServerImpl::RequestEvent(int eventType, unsigned int objectID, unsigned int targetID, unsigned int secondID, unsigned long flag, unsigned int sessionID) {
    CRequestEventPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUEST_EVENT, &packet) != 0)
        return;
    packet->EventType = (unsigned char)eventType;
    packet->ShipID = objectID;
    packet->TargetID = targetID;
    packet->SecondID = secondID;
    packet->Flag = (unsigned char)flag;
    PushToServer(packet);
}

void IServerImpl::RequestCancel(int eventType, unsigned int objectID, unsigned int targetID, unsigned long arg3, unsigned int sessionID) {
    CRequestCancelPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQUEST_CANCEL, &packet) != 0)
        return;
    packet->EventType = (unsigned char)eventType;
    packet->ShipID = objectID;
    packet->TargetID = targetID;
    packet->Field_0x0c = (unsigned char)arg3;
    PushToServer(packet);
}

void IServerImpl::MineAsteroid(unsigned int systemID, const Vector& position, unsigned int lootID, unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID) {
    CMineAsteroidPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_MINEASTEROID, &packet) != 0)
        return;
    packet->SystemID = systemID;
    std::memcpy(&packet->Position.x, &position.x, sizeof(packet->Position.x));
    std::memcpy(&packet->Position.y, &position.y, sizeof(packet->Position.y));
    std::memcpy(&packet->Position.z, &position.z, sizeof(packet->Position.z));
    packet->LootID = lootID;
    packet->SecondaryLoot = secondaryLoot;
    packet->Quantity = quantity;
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
    packet->ShipFrom = info.ShipFrom;
    packet->ObjectID = info.ObjectID;
    packet->ManeuverID = info.ManeuverID;
    PushToServer(packet);
}

void IServerImpl::InterfaceItemUsed(unsigned int sessionID, unsigned int itemID) {
    CInterfaceItemUsedPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_INTERFACEITEMUSED, &packet) != 0)
        return;
    packet->Value = itemID;
    PushToServer(packet);
}

void IServerImpl::AbortMission(unsigned int sessionID, unsigned int missionID) {
    CAbortMissionPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_ABORT_MISSION, &packet) != 0)
        return;
    packet->Value = missionID;
    PushToServer(packet);
}

void IServerImpl::RTCDone(unsigned int sessionID, unsigned int rtcID) {
    CRTCDonePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_RTCDONE, &packet) != 0)
        return;
    packet->Value = rtcID;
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
    packet->Buttons = buttons;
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
    packet->Action = PLAYER_TRADE_INITIATE_TRADE;
    packet->TargetPlayer = targetSessionID;
    PushToServer(packet);
}

void IServerImpl::TerminateTrade(unsigned int sessionID, int reason) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;
    packet->Action = PLAYER_TRADE_TERMINATE_TRADE;
    packet->Reason = reason;
    PushToServer(packet);
}

void IServerImpl::AcceptTrade(unsigned int sessionID, bool accepted) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;
    packet->Action = PLAYER_TRADE_ACCEPT_TRADE;
    packet->Accepted = (unsigned char)accepted;
    PushToServer(packet);
}

void IServerImpl::SetTradeMoney(unsigned int sessionID, unsigned long money) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;
    packet->Action = PLAYER_TRADE_SET_TRADE_MONEY;
    packet->Money = (int)money;
    PushToServer(packet);
}

void IServerImpl::AddTradeEquip(unsigned int sessionID, const EquipDesc& equip) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;
    packet->Action = PLAYER_TRADE_ADD_TRADE_EQUIP;
    packet->EquipArchID = equip.GetArchID();
    packet->EquipCount = equip.GetCount();
    packet->EquipHealth = equip.Health;
    packet->EquipID = equip.GetID();
    PushToServer(packet);
}

void IServerImpl::DelTradeEquip(unsigned int sessionID, const EquipDesc& equip) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;
    packet->Action = PLAYER_TRADE_DEL_TRADE_EQUIP;
    packet->EquipArchID = equip.GetArchID();
    packet->EquipCount = equip.GetCount();
    packet->EquipID = equip.GetID();
    PushToServer(packet);
}

void IServerImpl::RequestTrade(unsigned int sessionID, unsigned int targetSessionID) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;
    packet->Action = PLAYER_TRADE_REQUEST_TRADE;
    packet->TargetPlayer = targetSessionID;
    PushToServer(packet);
}

void IServerImpl::StopTradeRequest(unsigned int sessionID) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;
    packet->Action = PLAYER_TRADE_STOP_TRADE_REQUEST;
    packet->TargetPlayer = sessionID;
    PushToServer(packet);
}

void IServerImpl::ReqDifficultyScale(float scale, unsigned int sessionID) {
    CRequestDifficultyScalePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_CLIENT_REQDIFFICULTYSCALE, &packet) != 0)
        return;
    packet->Value = scale;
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
    packet->Value = baseID;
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
        packet->DataSize = 0;
        packet->Data = nullptr;
    } else {
        packet->DataSize = size;
        packet->Data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
        std::memcpy(packet->Data, msgData, size);
    }
    packet->TargetID = targetID.ID;
    PushToServer(packet);
}

