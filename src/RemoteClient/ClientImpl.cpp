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
    CFireWeaponPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_FIREWEAPON, &typedPacket) != 0)
        return;

    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_TargetPos = info.targetPos;
    typedPacket->m_Hardpoints = info.hardpoints;
    PushToClient(clientID, typedPacket);
}

void CClientImpl::SendCommonActivateEquip(unsigned int clientID, const ActivateEquipInfo& info) {
    CActivateEquipPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_ACTIVATEEQUIP, &typedPacket) != 0)
        return;

    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_EquipID = info.equipID;
    typedPacket->m_Active = info.activate;
    PushToClient(clientID, typedPacket);
}

void CClientImpl::SendCommonActivateCruise(unsigned int clientID, const ActivateCruiseInfo& info) {
    CActivateCruisePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_ACTIVATECRUISE, &typedPacket) != 0)
        return;

    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_Active = info.activate;
    typedPacket->m_DisruptCruise = info.disruptCruise;
    PushToClient(clientID, typedPacket);
}

void CClientImpl::SendCommonActivateThrusters(unsigned int clientID, const ActivateThrustersInfo& info) {
    CActivateThrustersPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_ACTIVATETHRUSTERS, &typedPacket) != 0)
        return;

    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_Active = info.activate;
    PushToClient(clientID, typedPacket);
}

void CClientImpl::SendCommonSetTarget(unsigned int clientID, const SetTargetInfo& info) {
    CSetTargetPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SETTARGET, &typedPacket) != 0)
        return;

    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_TargetID = info.targetObjectID;
    typedPacket->m_SubObjID = info.subObjID;
    typedPacket->m_TargetSubObjID = info.targetSubObjID;
    PushToClient(clientID, typedPacket);
}

void CClientImpl::SendCommonTractorObjects(unsigned int clientID, const TractorObjectsInfo& info) {
    CTractorObjectsPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_TRACTOROBJECTS, &typedPacket) != 0)
        return;

    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_TractorEquipID = info.tractorEquipID;
    typedPacket->m_TargetIDs = info.targetIDs;
    PushToClient(clientID, typedPacket);
}

void CClientImpl::SendCommonGoTradeLane(unsigned int clientID, const GoTradelaneInfo& info) {
    CGoTradeLanePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_GOTRADELANE, &typedPacket) != 0)
        return;

    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_TradelaneRing1 = info.tradelaneRing1;
    typedPacket->m_TradelaneRing2 = info.tradelaneRing2;
    typedPacket->m_MidLane = info.midLane;
    PushToClient(clientID, typedPacket);
}

void CClientImpl::SendCommonStopTradeLane(unsigned int clientID, unsigned int shipID,
                                          unsigned int tradelaneRing1, unsigned int tradelaneRing2) {
    CStopTradeLanePacket* typed = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_STOPTRADELANE, &typed) == 0)
    {
        // Retail ignores the last two arguments; the constructor zeroes both rings.
        typed->m_ShipID = shipID;
        PushToClient(clientID, typed);
    }
}

void CClientImpl::SendCommonJettisonCargo(unsigned int clientID, const JettisonCargoInfo& info) {
    CJettisonCargoPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_JETTISONCARGO, &typedPacket) != 0)
        return;

    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_ItemID = info.itemID;
    typedPacket->m_Count = info.count;
    PushToClient(clientID, typedPacket);
}

void CClientImpl::OnConnect(unsigned int clientID) {
}

void CClientImpl::SendCommonUpdateObject(unsigned int clientID, const CommonUpdateObjectInfo& info) {
    CUpdateObjectPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_UPDATEOBJECT, &typedPacket) != 0)
        return;

    typedPacket->m_State = info.state;
    typedPacket->m_ObjectID = info.objectID;
    typedPacket->m_Position = info.position;
    typedPacket->m_Orientation = info.orientation;
    memcpy(&typedPacket->m_UpdateTime, &info.timestamp, sizeof(float));
    memcpy(&typedPacket->m_Throttle, &info.throttle, sizeof(float));
    PushToClient(clientID, typedPacket);
}

void CClientImpl::SendCommonSetWeaponGroup(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CSetWeaponGroupPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SET_WEAPON_GROUP, &typedPacket) != 0)
        return;

    // BorrowData keeps the caller's block with the ownership byte 0 (never writes or
    // frees it); its parameter is non-const only because the packet field is.
    typedPacket->BorrowData(const_cast<unsigned char*>(data), size);
    PushToClient(clientID, typedPacket);
}

void CClientImpl::SendCommonSetVisitedState(unsigned int clientID, unsigned char* data, unsigned int size) {
    CSetVisitedStatePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SET_VISITED_STATE, &typedPacket) == 0)
    {
        typedPacket->AdoptData(data, size);
        PushToClient(clientID, typedPacket);
    }
}

void CClientImpl::SendCommonRequestBestPath(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CRequestBestPathPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_REQUEST_BEST_PATH, &typedPacket) == 0)
    {
        typedPacket->CopyData(data, size);
        PushToClient(clientID, typedPacket);
    }
}

void CClientImpl::SendCommonRequestPlayerStats(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CRequestPlayerStatsPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_REQUEST_PLAYER_STATS, &typedPacket) == 0)
    {
        typedPacket->CopyData(data, size);
        PushToClient(clientID, typedPacket);
    }
}

void CClientImpl::SendCommonPopUpDialog(unsigned int clientID, const FmtStr& title, const FmtStr& text,
                                        unsigned int buttons) {
    CPopUpDialogPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_POP_UP_DIALOG, &typedPacket) != 0)
        return;

    typedPacket->m_TitleSize = RPCGetFlattenedFmtStrSize(title);
    typedPacket->m_TitleData = static_cast<unsigned char*>(::operator new(typedPacket->m_TitleSize, std::nothrow));
    title.Flatten(typedPacket->m_TitleData, typedPacket->m_TitleSize);
    typedPacket->m_TextSize = RPCGetFlattenedFmtStrSize(text);
    typedPacket->m_TextData = static_cast<unsigned char*>(::operator new(typedPacket->m_TextSize, std::nothrow));
    text.Flatten(typedPacket->m_TextData, typedPacket->m_TextSize);
    typedPacket->m_Buttons = buttons;
    PushToClient(clientID, typedPacket);
}

void CClientImpl::SendCommonRequestGroupPositions(unsigned int clientID, unsigned char* data, unsigned int size) {
    CRequestGroupPositionsPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS, &typedPacket) == 0)
    {
        typedPacket->AdoptData(data, size);
        PushToClient(clientID, typedPacket);
    }
}

void CClientImpl::SendCommonSetMissionLog(unsigned int clientID, unsigned char* data, unsigned int size) {
    CSetMissionLogPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SET_MISSION_LOG, &typedPacket) == 0)
    {
        typedPacket->AdoptData(data, size);
        PushToClient(clientID, typedPacket);
    }
}

void CClientImpl::SendCommonSetInterfaceState(unsigned int clientID, unsigned char* data, unsigned int size) {
    CSetInterfaceStatePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_SET_INTERFACE_STATE, &typedPacket) == 0)
    {
        typedPacket->AdoptData(data, size);
        PushToClient(clientID, typedPacket);
    }
}

void CClientImpl::SendCommonRequestRankLevel(unsigned int clientID, unsigned char* data, unsigned int size) {
    CRequestRankLevelPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_REQUEST_RANK_LEVEL, &typedPacket) == 0)
    {
        typedPacket->AdoptData(data, size);
        PushToClient(clientID, typedPacket);
    }
}

void CClientImpl::SendCommonPlayerTradeInitiateTrade(unsigned int clientID, unsigned int shipID) {
    CPlayerTradePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &typedPacket) != 0)
        return;

    typedPacket->m_Action = PLAYER_TRADE_INITIATE_TRADE;
    typedPacket->m_TargetPlayer = shipID;
    PushToClient(clientID, typedPacket);
}

void CClientImpl::SendCommonPlayerTradeTerminateTrade(unsigned int clientID, int reason) {
    CPlayerTradePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &typedPacket) != 0)
        return;

    typedPacket->m_Action = PLAYER_TRADE_TERMINATE_TRADE;
    typedPacket->m_Reason = reason;
    PushToClient(clientID, typedPacket);
}

void CClientImpl::SendCommonPlayerTradeAcceptTrade(unsigned int clientID, unsigned int shipID, bool accepted) {
    CPlayerTradePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &typedPacket) != 0)
        return;

    typedPacket->m_Action = PLAYER_TRADE_ACCEPT_TRADE;
    typedPacket->m_TargetPlayer = shipID;
    typedPacket->m_Accepted = (unsigned char)accepted;
    PushToClient(clientID, typedPacket);
}

void CClientImpl::SendCommonPlayerTradeSetTradeMoney(unsigned int clientID, unsigned int shipID, unsigned long money) {
    CPlayerTradePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &typedPacket) != 0)
        return;

    typedPacket->m_Action = PLAYER_TRADE_SET_TRADE_MONEY;
    typedPacket->m_Money = (int)money;
    typedPacket->m_TargetPlayer = shipID;
    PushToClient(clientID, typedPacket);
}

void CClientImpl::SendCommonPlayerTradeAddTradeEquip(unsigned int clientID, unsigned int shipID, const EquipDesc& item) {
    CPlayerTradePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &typedPacket) != 0)
        return;

    typedPacket->m_Action = PLAYER_TRADE_ADD_TRADE_EQUIP;
    typedPacket->m_EquipArchID = item.m_ArchID;
    typedPacket->m_EquipCount = item.m_Count;
    typedPacket->m_EquipHealth = item.m_Health;
    typedPacket->m_TargetPlayer = shipID;
    typedPacket->m_EquipID = item.m_ID;
    PushToClient(clientID, typedPacket);
}

void CClientImpl::SendCommonPlayerTradeDelTradeEquip(unsigned int clientID, unsigned int shipID, const EquipDesc& item) {
    CPlayerTradePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &typedPacket) != 0)
        return;

    typedPacket->m_Action = PLAYER_TRADE_DEL_TRADE_EQUIP;
    typedPacket->m_EquipArchID = item.m_ArchID;
    typedPacket->m_EquipCount = item.m_Count;
    typedPacket->m_TargetPlayer = shipID;
    typedPacket->m_EquipID = item.m_ID;
    PushToClient(clientID, typedPacket);
}

void CClientImpl::SendCommonPlayerTradeRequestTrade(unsigned int clientID, unsigned int shipID) {
    CPlayerTradePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &typedPacket) != 0)
        return;

    typedPacket->m_Action = PLAYER_TRADE_REQUEST_TRADE;
    typedPacket->m_TargetPlayer = shipID;
    PushToClient(clientID, typedPacket);
}

void CClientImpl::SendCommonPlayerTradeStopTradeRequest(unsigned int clientID, unsigned int shipID) {
    CPlayerTradePacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_PLAYER_TRADE, &typedPacket) != 0)
        return;

    typedPacket->m_Action = PLAYER_TRADE_STOP_TRADE_REQUEST;
    typedPacket->m_TargetPlayer = shipID;
    PushToClient(clientID, typedPacket);
}

void CClientImpl::DumpPacketStats(const char* name) {
    RPCGetRemotePacketFactory()->DumpStats(name);
}

void CClientImpl::SendCommonChatMsg(ChatID targetID, ChatID senderID, unsigned long size, const void* data) {
    CChatMsgPacket* typedPacket = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_COMMON_CHATMSG, &typedPacket) != 0)
        return;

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
    typedPacket->m_TargetID = targetID.m_ID;
    typedPacket->m_SenderID = senderID.m_ID;
    // The client id is the CHAT_ID's low word (.text:06d8c4ed).
    PushToClient((unsigned short)targetID.m_ID, typedPacket);
}

