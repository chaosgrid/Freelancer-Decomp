// CClientImpl's senders for the common packets: each IClient::SendCommon* call
// allocates a packet from the packet factory, fills it from the arguments and pushes it to the
// client. Also the global g_Client object.
//
// The class is declared in ClientImpl.h.
//
// Retail: RemoteClient.dll, class CClientImpl.

#include <windows.h>
#include "ClientImpl.h"
#include "Server/IServerTypes.h"
#include "Common/EquipDesc.h"
#include "RPC/IClientArgs.h"
#include <windows.h>

#include "RPC/Packet.h"
#include "DALib/Net.h"
#include "../RemoteCommon/CommonPacketCodecs.h"

CClientImpl g_Client;

CClientImpl::CClientImpl()
    : m_PacketFactory(nullptr), m_Host(nullptr), m_ClientProxies{}, m_NumClients(0),
      Field_0x214(0), m_Started(false) {}
CClientImpl::~CClientImpl() {}

IClient::IClient() {}
IClient::IClient(const IClient& other) {}
IClient& IClient::operator=(const IClient& other) { return *this; }

void CClientImpl::SendCommonFireWeapon(unsigned int clientID, const FireWeaponInfo& info) {
    CFireWeaponPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_FIREWEAPON, &packet) != 0)
        return;

    packet->SetInfo(info);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonActivateEquip(unsigned int clientID, const ActivateEquipInfo& info) {
    CActivateEquipPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_ACTIVATEEQUIP, &packet) != 0)
        return;

    packet->SetInfo(info);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonActivateCruise(unsigned int clientID, const ActivateCruiseInfo& info) {
    CActivateCruisePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_ACTIVATECRUISE, &packet) != 0)
        return;

    packet->SetInfo(info);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonActivateThrusters(unsigned int clientID, const ActivateThrustersInfo& info) {
    CActivateThrustersPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_ACTIVATETHRUSTERS, &packet) != 0)
        return;

    packet->SetInfo(info);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonSetTarget(unsigned int clientID, const SetTargetInfo& info) {
    CSetTargetPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SETTARGET, &packet) != 0)
        return;

    packet->SetInfo(info);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonTractorObjects(unsigned int clientID, const TractorObjectsInfo& info) {
    CTractorObjectsPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_TRACTOROBJECTS, &packet) != 0)
        return;

    packet->SetInfo(info);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonGoTradeLane(unsigned int clientID, const GoTradelaneInfo& info) {
    CGoTradeLanePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_GOTRADELANE, &packet) != 0)
        return;

    packet->SetInfo(info);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonStopTradeLane(unsigned int clientID, unsigned int shipID,
                                          unsigned int tradelaneRing1, unsigned int tradelaneRing2) {
    CStopTradeLanePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_STOPTRADELANE, &packet) == 0)
    {
        // Retail ignores the last two arguments; the constructor zeroes both rings.
        packet->m_ShipID = shipID;
        PushToClient(clientID, packet);
    }
}

void CClientImpl::SendCommonJettisonCargo(unsigned int clientID, const JettisonCargoInfo& info) {
    CJettisonCargoPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_JETTISONCARGO, &packet) != 0)
        return;

    packet->SetInfo(info);
    PushToClient(clientID, packet);
}

void CClientImpl::OnConnect(unsigned int clientID) {
}

void CClientImpl::SendCommonUpdateObject(unsigned int clientID, const CommonUpdateObjectInfo& info) {
    CUpdateObjectPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_UPDATEOBJECT, &packet) != 0)
        return;

    packet->m_State = info.state;
    packet->m_ObjectID = info.objectID;
    packet->m_Position = info.position;
    packet->m_Orientation = info.orientation;
    memcpy(&packet->m_UpdateTime, &info.timestamp, sizeof(float));
    memcpy(&packet->m_Throttle, &info.throttle, sizeof(float));
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonSetWeaponGroup(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CSetWeaponGroupPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SET_WEAPON_GROUP, &packet) != 0)
        return;

    // BorrowData keeps the caller's block with the ownership byte 0 (never writes or
    // frees it); its parameter is non-const only because the packet field is.
    packet->BorrowData(const_cast<unsigned char*>(data), size);
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonSetVisitedState(unsigned int clientID, unsigned char* data, unsigned int size) {
    CSetVisitedStatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SET_VISITED_STATE, &packet) == 0)
    {
        packet->AdoptData(data, size);
        PushToClient(clientID, packet);
    }
}

void CClientImpl::SendCommonRequestBestPath(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CRequestBestPathPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_REQUEST_BEST_PATH, &packet) == 0)
    {
        packet->CopyData(data, size);
        PushToClient(clientID, packet);
    }
}

void CClientImpl::SendCommonRequestPlayerStats(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CRequestPlayerStatsPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_REQUEST_PLAYER_STATS, &packet) == 0)
    {
        packet->CopyData(data, size);
        PushToClient(clientID, packet);
    }
}

void CClientImpl::SendCommonPopUpDialog(unsigned int clientID, const FmtStr& title, const FmtStr& text,
                                        unsigned int buttons) {
    CPopUpDialogPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_POP_UP_DIALOG, &packet) != 0)
        return;

    packet->m_TitleSize = RPCGetFlattenedFmtStrSize(title);
    packet->m_TitleData = static_cast<unsigned char*>(::operator new(packet->m_TitleSize, std::nothrow));
    title.Flatten(packet->m_TitleData, packet->m_TitleSize);
    packet->m_TextSize = RPCGetFlattenedFmtStrSize(text);
    packet->m_TextData = static_cast<unsigned char*>(::operator new(packet->m_TextSize, std::nothrow));
    text.Flatten(packet->m_TextData, packet->m_TextSize);
    packet->m_Buttons = buttons;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonRequestGroupPositions(unsigned int clientID, unsigned char* data, unsigned int size) {
    CRequestGroupPositionsPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS, &packet) == 0)
    {
        packet->AdoptData(data, size);
        PushToClient(clientID, packet);
    }
}

void CClientImpl::SendCommonSetMissionLog(unsigned int clientID, unsigned char* data, unsigned int size) {
    CSetMissionLogPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SET_MISSION_LOG, &packet) == 0)
    {
        packet->AdoptData(data, size);
        PushToClient(clientID, packet);
    }
}

void CClientImpl::SendCommonSetInterfaceState(unsigned int clientID, unsigned char* data, unsigned int size) {
    CSetInterfaceStatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SET_INTERFACE_STATE, &packet) == 0)
    {
        packet->AdoptData(data, size);
        PushToClient(clientID, packet);
    }
}

void CClientImpl::SendCommonRequestRankLevel(unsigned int clientID, unsigned char* data, unsigned int size) {
    CRequestRankLevelPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_REQUEST_RANK_LEVEL, &packet) == 0)
    {
        packet->AdoptData(data, size);
        PushToClient(clientID, packet);
    }
}

void CClientImpl::SendCommonPlayerTradeInitiateTrade(unsigned int clientID, unsigned int shipID) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;

    packet->m_Action = PLAYER_TRADE_INITIATE_TRADE;
    packet->m_TargetPlayer = shipID;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeTerminateTrade(unsigned int clientID, int reason) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;

    packet->m_Action = PLAYER_TRADE_TERMINATE_TRADE;
    packet->m_Reason = reason;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeAcceptTrade(unsigned int clientID, unsigned int shipID, bool accepted) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;

    packet->m_Action = PLAYER_TRADE_ACCEPT_TRADE;
    packet->m_TargetPlayer = shipID;
    packet->m_Accepted = (unsigned char)accepted;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeSetTradeMoney(unsigned int clientID, unsigned int shipID, unsigned long money) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;

    packet->m_Action = PLAYER_TRADE_SET_TRADE_MONEY;
    packet->m_Money = (int)money;
    packet->m_TargetPlayer = shipID;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeAddTradeEquip(unsigned int clientID, unsigned int shipID, const EquipDesc& item) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;

    packet->m_Action = PLAYER_TRADE_ADD_TRADE_EQUIP;
    packet->m_EquipArchID = item.m_ArchID;
    packet->m_EquipCount = item.m_Count;
    packet->m_EquipHealth = item.m_Health;
    packet->m_TargetPlayer = shipID;
    packet->m_EquipID = item.m_ID;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeDelTradeEquip(unsigned int clientID, unsigned int shipID, const EquipDesc& item) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;

    packet->m_Action = PLAYER_TRADE_DEL_TRADE_EQUIP;
    packet->m_EquipArchID = item.m_ArchID;
    packet->m_EquipCount = item.m_Count;
    packet->m_TargetPlayer = shipID;
    packet->m_EquipID = item.m_ID;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeRequestTrade(unsigned int clientID, unsigned int shipID) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;

    packet->m_Action = PLAYER_TRADE_REQUEST_TRADE;
    packet->m_TargetPlayer = shipID;
    PushToClient(clientID, packet);
}

void CClientImpl::SendCommonPlayerTradeStopTradeRequest(unsigned int clientID, unsigned int shipID) {
    CPlayerTradePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &packet) != 0)
        return;

    packet->m_Action = PLAYER_TRADE_STOP_TRADE_REQUEST;
    packet->m_TargetPlayer = shipID;
    PushToClient(clientID, packet);
}

void CClientImpl::DumpPacketStats(const char* name) {
    RPCGetRemotePacketFactory()->DumpStats(name);
}

void CClientImpl::SendCommonChatMsg(ChatID targetID, ChatID senderID, unsigned long size, const void* data) {
    CChatMsgPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_CHATMSG, &packet) != 0)
        return;

    if (data != nullptr && size != 0)
    {
        packet->m_DataSize = size;
        packet->m_Data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
        memcpy(packet->m_Data, data, size);
    }
    else
    {
        packet->m_DataSize = 0;
        packet->m_Data = nullptr;
    }
    packet->m_TargetID = targetID.m_ID;
    packet->m_SenderID = senderID.m_ID;
    // The client id is the CHAT_ID's low word (.text:06d8c4ed).
    PushToClient((unsigned short)targetID.m_ID, packet);
}

