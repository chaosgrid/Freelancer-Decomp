// CClientImpl's senders for the common packets: each IClient::SendCommon* call
// allocates a packet from the packet factory, fills it from the arguments and pushes it to the
// client. Also the global g_Client object.
//
// The class is declared in ClientImpl.h.
//
// Retail: RemoteClient.dll, class CClientImpl.

#include <windows.h>
#include "ClientImpl.h"
#include "../include/server_types.h"
#include "common_text.h"
#include "common_goods.h"
#include "rpc_iclient_args.h"
#include <windows.h>

#include "../include/rpc_packet.h"
#include "dalib_net.h"
#include "../RemoteCommon/remote_packet_codecs.h"

CClientImpl g_Client;

CClientImpl::CClientImpl()
    : m_PacketFactory(nullptr), m_Host(nullptr), m_ClientProxies{}, m_NumClients(0),
      Field_0x214(0), m_Started(false) {}
CClientImpl::~CClientImpl() {}

IClient::IClient() {}
IClient::IClient(const IClient& other) {}
IClient& IClient::operator=(const IClient& other) { return *this; }

void CClientImpl::SendCommonFireWeapon(unsigned int clientID, const XFireWeaponInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON), &packet) != 0)
        return;

    CFireWeaponPacket* typedPacket = static_cast<CFireWeaponPacket*>(packet);
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_TargetPos = info.TargetPos;
    typedPacket->m_Hardpoints = info.Hardpoints;
    PushToClient(clientID, packet->AsRaw());
}

void CClientImpl::SendCommonActivateEquip(unsigned int clientID, const XActivateEquip& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP), &packet) != 0)
        return;

    CActivateEquipPacket* typedPacket = static_cast<CActivateEquipPacket*>(packet);
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_EquipID = info.EquipId;
    typedPacket->m_Active = info.bActivate;
    PushToClient(clientID, packet->AsRaw());
}

void CClientImpl::SendCommonActivateCruise(unsigned int clientID, const XActivateCruise& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE), &packet) != 0)
        return;

    CActivateCruisePacket* typedPacket = static_cast<CActivateCruisePacket*>(packet);
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_Active = info.bActivate;
    typedPacket->m_DisruptCruise = info.bDisruptCruise;
    PushToClient(clientID, packet->AsRaw());
}

void CClientImpl::SendCommonActivateThrusters(unsigned int clientID, const XActivateThrusters& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS), &packet) != 0)
        return;

    CActivateThrustersPacket* typedPacket = static_cast<CActivateThrustersPacket*>(packet);
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_Active = info.bActivate;
    PushToClient(clientID, packet->AsRaw());
}

void CClientImpl::SendCommonSetTarget(unsigned int clientID, const XSetTarget& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SETTARGET), &packet) != 0)
        return;

    CSetTargetPacket* typedPacket = static_cast<CSetTargetPacket*>(packet);
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_TargetID = info.TargetObjectId;
    typedPacket->m_SubObjID = info.SubObjId;
    typedPacket->m_TargetSubObjID = info.TargetSubObjId;
    PushToClient(clientID, packet->AsRaw());
}

void CClientImpl::SendCommonTractorObjects(unsigned int clientID, const XTractorObjects& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS), &packet) != 0)
        return;

    CTractorObjectsPacket* typedPacket = static_cast<CTractorObjectsPacket*>(packet);
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_TractorEquipID = info.TractorEquipId;
    typedPacket->m_TargetIDs = info.TargetIds;
    PushToClient(clientID, packet->AsRaw());
}

void CClientImpl::SendCommonGoTradeLane(unsigned int clientID, const XGoTradelane& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE), &packet) != 0)
        return;

    CGoTradeLanePacket* typedPacket = static_cast<CGoTradeLanePacket*>(packet);
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_TradelaneRing1 = info.TradelaneRing1;
    typedPacket->m_TradelaneRing2 = info.TradelaneRing2;
    typedPacket->m_MidLane = info.bMidLane;
    PushToClient(clientID, packet->AsRaw());
}

void CClientImpl::SendCommonStopTradeLane(unsigned int clientID, unsigned int shipID,
                                          unsigned int tradelaneRing1, unsigned int tradelaneRing2) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE), &packet) == 0)
    {
        // Retail ignores the last two arguments; the constructor zeroes both rings.
        static_cast<CStopTradeLanePacket*>(packet)->m_ShipID = shipID;
        PushToClient(clientID, packet->AsRaw());
    }
}

void CClientImpl::SendCommonJettisonCargo(unsigned int clientID, const XJettisonCargo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO), &packet) != 0)
        return;

    CJettisonCargoPacket* typedPacket = static_cast<CJettisonCargoPacket*>(packet);
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_ItemID = info.ItemId;
    typedPacket->m_Count = info.Count;
    PushToClient(clientID, packet->AsRaw());
}

void CClientImpl::OnConnect(unsigned int clientID) {
}

void CClientImpl::SendCommonUpdateObject(unsigned int clientID, const CommonUpdateObjectInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT), &packet) != 0)
        return;

    CUpdateObjectPacket* typedPacket = static_cast<CUpdateObjectPacket*>(packet);
    typedPacket->m_State = info.state;
    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_Position = info.position;
    typedPacket->m_Orientation = info.orientation;
    memcpy(&typedPacket->m_UpdateTime, &info.timestamp, sizeof(float));
    memcpy(&typedPacket->m_Throttle, &info.throttle, sizeof(float));
    PushToClient(clientID, packet->AsRaw());
}

void CClientImpl::SendCommonSetWeaponGroup(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP), &packet) != 0)
        return;

    CSetWeaponGroupPacket* typedPacket = static_cast<CSetWeaponGroupPacket*>(packet);
    // BorrowData keeps the caller's block with the ownership byte 0 (never writes or
    // frees it); its parameter is non-const only because the packet field is.
    typedPacket->BorrowData(const_cast<unsigned char*>(data), size);
    PushToClient(clientID, packet->AsRaw());
}

void CClientImpl::SendCommonSetVisitedState(unsigned int clientID, unsigned char* data, unsigned int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE), &packet) == 0)
    {
        CSetVisitedStatePacket* typedPacket = static_cast<CSetVisitedStatePacket*>(packet);
        typedPacket->AdoptData(data, size);
        PushToClient(clientID, packet->AsRaw());
    }
}

void CClientImpl::SendCommonRequestBestPath(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH), &packet) == 0)
    {
        CRequestBestPathPacket* typedPacket = static_cast<CRequestBestPathPacket*>(packet);
        typedPacket->CopyData(data, size);
        PushToClient(clientID, packet->AsRaw());
    }
}

void CClientImpl::SendCommonRequestPlayerStats(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS), &packet) == 0)
    {
        CRequestPlayerStatsPacket* typedPacket = static_cast<CRequestPlayerStatsPacket*>(packet);
        typedPacket->CopyData(data, size);
        PushToClient(clientID, packet->AsRaw());
    }
}

void CClientImpl::SendCommonPopUpDialog(unsigned int clientID, const FmtStr& title, const FmtStr& text,
                                        unsigned int buttons) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG), &packet) == 0)
    {
        CPopUpDialogPacket* typedPacket = static_cast<CPopUpDialogPacket*>(packet);
        typedPacket->m_TitleSize = RPCGetFlattenedFmtStrSize(title);
        typedPacket->m_TitleData = static_cast<unsigned char*>(::operator new(typedPacket->m_TitleSize, std::nothrow));
        title.flatten(typedPacket->m_TitleData, typedPacket->m_TitleSize);
        typedPacket->m_TextSize = RPCGetFlattenedFmtStrSize(text);
        typedPacket->m_TextData = static_cast<unsigned char*>(::operator new(typedPacket->m_TextSize, std::nothrow));
        text.flatten(typedPacket->m_TextData, typedPacket->m_TextSize);
        typedPacket->m_Buttons = buttons;
        PushToClient(clientID, packet->AsRaw());
    }
}

void CClientImpl::SendCommonRequestGroupPositions(unsigned int clientID, unsigned char* data, unsigned int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS), &packet) == 0)
    {
        CRequestGroupPositionsPacket* typedPacket = static_cast<CRequestGroupPositionsPacket*>(packet);
        typedPacket->AdoptData(data, size);
        PushToClient(clientID, packet->AsRaw());
    }
}

void CClientImpl::SendCommonSetMissionLog(unsigned int clientID, unsigned char* data, unsigned int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG), &packet) == 0)
    {
        CSetMissionLogPacket* typedPacket = static_cast<CSetMissionLogPacket*>(packet);
        typedPacket->AdoptData(data, size);
        PushToClient(clientID, packet->AsRaw());
    }
}

void CClientImpl::SendCommonSetInterfaceState(unsigned int clientID, unsigned char* data, unsigned int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE), &packet) == 0)
    {
        CSetInterfaceStatePacket* typedPacket = static_cast<CSetInterfaceStatePacket*>(packet);
        typedPacket->AdoptData(data, size);
        PushToClient(clientID, packet->AsRaw());
    }
}

void CClientImpl::SendCommonRequestRankLevel(unsigned int clientID, unsigned char* data, unsigned int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL), &packet) == 0)
    {
        CRequestRankLevelPacket* typedPacket = static_cast<CRequestRankLevelPacket*>(packet);
        typedPacket->AdoptData(data, size);
        PushToClient(clientID, packet->AsRaw());
    }
}

void CClientImpl::SendCommonPlayerTradeInitiateTrade(unsigned int clientID, unsigned int shipID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), &packet) != 0)
        return;

    CPlayerTradePacket* typedPacket = static_cast<CPlayerTradePacket*>(packet);
    typedPacket->m_Action = PLAYER_TRADE_INITIATE_TRADE;
    typedPacket->m_TargetPlayer = shipID;
    PushToClient(clientID, packet->AsRaw());
}

void CClientImpl::SendCommonPlayerTradeTerminateTrade(unsigned int clientID, int reason) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), &packet) != 0)
        return;

    CPlayerTradePacket* typedPacket = static_cast<CPlayerTradePacket*>(packet);
    typedPacket->m_Action = PLAYER_TRADE_TERMINATE_TRADE;
    typedPacket->m_Reason = reason;
    PushToClient(clientID, packet->AsRaw());
}

void CClientImpl::SendCommonPlayerTradeAcceptTrade(unsigned int clientID, unsigned int shipID, bool accepted) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), &packet) != 0)
        return;

    CPlayerTradePacket* typedPacket = static_cast<CPlayerTradePacket*>(packet);
    typedPacket->m_Action = PLAYER_TRADE_ACCEPT_TRADE;
    typedPacket->m_TargetPlayer = shipID;
    typedPacket->m_Accepted = static_cast<unsigned char>(accepted);
    PushToClient(clientID, packet->AsRaw());
}

void CClientImpl::SendCommonPlayerTradeSetTradeMoney(unsigned int clientID, unsigned int shipID, unsigned long money) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), &packet) != 0)
        return;

    CPlayerTradePacket* typedPacket = static_cast<CPlayerTradePacket*>(packet);
    typedPacket->m_Action = PLAYER_TRADE_SET_TRADE_MONEY;
    typedPacket->m_Money = static_cast<int>(money);
    typedPacket->m_TargetPlayer = shipID;
    PushToClient(clientID, packet->AsRaw());
}

void CClientImpl::SendCommonPlayerTradeAddTradeEquip(unsigned int clientID, unsigned int shipID, const EquipDesc& item) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), &packet) != 0)
        return;

    CPlayerTradePacket* typedPacket = static_cast<CPlayerTradePacket*>(packet);
    typedPacket->m_Action = PLAYER_TRADE_ADD_TRADE_EQUIP;
    typedPacket->m_EquipArchID = item.ArchId;
    typedPacket->m_EquipCount = item.Count;
    const float* sourceHealth = &item.Health;
    float* destinationHealth = &typedPacket->m_EquipHealth;
    __asm {
        mov eax, sourceHealth
        mov edx, destinationHealth
        fld dword ptr [eax]
        fstp dword ptr [edx]
    }
    typedPacket->m_TargetPlayer = shipID;
    typedPacket->m_EquipID = item.Id;
    PushToClient(clientID, packet->AsRaw());
}

void CClientImpl::SendCommonPlayerTradeDelTradeEquip(unsigned int clientID, unsigned int shipID, const EquipDesc& item) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), &packet) != 0)
        return;

    CPlayerTradePacket* typedPacket = static_cast<CPlayerTradePacket*>(packet);
    typedPacket->m_Action = PLAYER_TRADE_DEL_TRADE_EQUIP;
    typedPacket->m_EquipArchID = item.ArchId;
    typedPacket->m_EquipCount = item.Count;
    typedPacket->m_TargetPlayer = shipID;
    typedPacket->m_EquipID = item.Id;
    PushToClient(clientID, packet->AsRaw());
}

void CClientImpl::SendCommonPlayerTradeRequestTrade(unsigned int clientID, unsigned int shipID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), &packet) != 0)
        return;

    CPlayerTradePacket* typedPacket = static_cast<CPlayerTradePacket*>(packet);
    typedPacket->m_Action = PLAYER_TRADE_REQUEST_TRADE;
    typedPacket->m_TargetPlayer = shipID;
    PushToClient(clientID, packet->AsRaw());
}

void CClientImpl::SendCommonPlayerTradeStopTradeRequest(unsigned int clientID, unsigned int shipID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), &packet) != 0)
        return;

    CPlayerTradePacket* typedPacket = static_cast<CPlayerTradePacket*>(packet);
    typedPacket->m_Action = PLAYER_TRADE_STOP_TRADE_REQUEST;
    typedPacket->m_TargetPlayer = shipID;
    PushToClient(clientID, packet->AsRaw());
}

void CClientImpl::DumpPacketStats(const char* name) {
    RPCGetRemotePacketFactory()->DumpStats(name);
}

void CClientImpl::SendCommonChatMsg(CHAT_ID targetID, CHAT_ID senderID, unsigned long size, const void* data) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_CHATMSG), &packet) != 0)
        return;

    CChatMsgPacket* typedPacket = static_cast<CChatMsgPacket*>(packet);
    if (data != nullptr && size != 0)
    {
        typedPacket->m_DataSize = size;
        typedPacket->m_Data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
        memcpy(typedPacket->m_Data, data, size);
    }
    else
    {
        typedPacket->m_DataSize = 0;
        typedPacket->m_Data = nullptr;
    }
    typedPacket->m_TargetID = targetID.Id;
    typedPacket->m_SenderID = senderID.Id;
    // The client id is the CHAT_ID's low word (.text:06d8c4ed).
    PushToClient(static_cast<unsigned short>(targetID.Id), packet->AsRaw());
}

