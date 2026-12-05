// Dispatch of packets received from remote clients: HandleClientPacket switches on channel and
// opcode, rebuilds the arguments of the call from the packet and calls the matching method of
// the local IServer.
//
// Retail: RemoteClient.dll, Network\FLServerPacketHandler.cpp.

#include <windows.h>
#include "ClientImpl.h"
#include "RPC/Packet.h"
#include "../RemoteCommon/ClientPacketCodecs.h"
#include "../RemoteCommon/CommonPacketCodecs.h"
#include "DACOM/DACOM.h"
#include "Server/IServerTypes.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Port/BitCast.h"
#include "Common/EquipDesc.h"

// Helpers local to this file.
namespace
{
    LoginInfo g_StaticLoginInfo = {};
    CreateCharacterInfo g_StaticCreateCharacterInfo = {};

    void DispatchClientPacket(unsigned int clientID, CDAPacket* packet)
    {
        IServer* server = RemoteClientGetServer();

        unsigned int channel = packet->GetChannel();
        unsigned int opcode = packet->GetOpcode();

        if (channel == PACKET_CHANNEL_COMMON) {
            switch (opcode) {
            case FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT):
            {
                const CUpdateObjectPacket* wire = static_cast<const CUpdateObjectPacket*>(packet);
                SPObjUpdateInfo info;
                info.objectID = wire->m_ObjectID;
                info.orientation = wire->m_Orientation;
                info.position = wire->m_Position;
                info.state = wire->m_State;
                // Retail moves both floats through the x87 stack; the time is widened to double
                // (exact), the throttle stored as float bits.
                info.timestamp = wire->m_UpdateTime;
                *reinterpret_cast<float*>(&info.throttleBits) = wire->m_Throttle;
                server->SPObjUpdate(info, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON):
            {
                const CFireWeaponPacket* wire = static_cast<const CFireWeaponPacket*>(packet);
                FireWeaponInfo info;
                wire->GetInfo(info);
                server->FireWeapon(clientID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SETTARGET):
            {
                const CSetTargetPacket* wire = static_cast<const CSetTargetPacket*>(packet);
                SetTargetInfo info;
                wire->GetInfo(info);
                server->SetTarget(clientID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_CHATMSG):
            {
                const CChatMsgPacket* wire = static_cast<const CChatMsgPacket*>(packet);
                RemoteClientGetChatServer()->SubmitChat(
                    ChatID((unsigned short)clientID), wire->m_DataSize,
                    wire->m_Data, ChatID(wire->m_TargetID), -1);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP):
            {
                const CActivateEquipPacket* wire = static_cast<const CActivateEquipPacket*>(packet);
                ActivateEquipInfo info;
                wire->GetInfo(info);
                server->ActivateEquip(clientID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE):
            {
                const CActivateCruisePacket* wire = static_cast<const CActivateCruisePacket*>(packet);
                ActivateCruiseInfo info;
                wire->GetInfo(info);
                server->ActivateCruise(clientID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE):
            {
                const CGoTradeLanePacket* wire = static_cast<const CGoTradeLanePacket*>(packet);
                GoTradelaneInfo info;
                wire->GetInfo(info);
                server->GoTradelane(clientID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE):
            {
                const CStopTradeLanePacket* wire = static_cast<const CStopTradeLanePacket*>(packet);
                server->StopTradelane(clientID, wire->m_ShipID, wire->m_TradeLaneRing1, wire->m_TradeLaneRing2);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP):
            {
                const CSetWeaponGroupPacket* wire = static_cast<const CSetWeaponGroupPacket*>(packet);
                server->SetWeaponGroup(clientID, wire->m_Data, (int)wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE):
            {
                const CPlayerTradePacket* wire = static_cast<const CPlayerTradePacket*>(packet);
                switch (wire->m_Action)
                {
                case PLAYER_TRADE_INITIATE_TRADE:
                    server->InitiateTrade(clientID, wire->m_TargetPlayer);
                    break;
                case PLAYER_TRADE_TERMINATE_TRADE:
                    server->TerminateTrade(clientID, wire->m_Reason);
                    break;
                case PLAYER_TRADE_SET_TRADE_MONEY:
                    server->SetTradeMoney(clientID, (unsigned long)wire->m_Money);
                    break;
                case PLAYER_TRADE_ADD_TRADE_EQUIP:
                {
                    EquipDesc equip;
                    equip.SetArchID(wire->m_EquipArchID);
                    equip.SetCount(wire->m_EquipCount);
                    equip.SetStatus(wire->m_EquipHealth);
                    equip.SetID(wire->m_EquipID);
                    server->AddTradeEquip(clientID, equip);
                    break;
                }
                case PLAYER_TRADE_DEL_TRADE_EQUIP:
                {
                    EquipDesc equip;
                    equip.SetArchID(wire->m_EquipArchID);
                    equip.SetCount(wire->m_EquipCount);
                    equip.SetID(wire->m_EquipID);
                    server->DelTradeEquip(clientID, equip);
                    break;
                }
                case PLAYER_TRADE_REQUEST_TRADE:
                    server->RequestTrade(clientID, wire->m_TargetPlayer);
                    break;
                case PLAYER_TRADE_ACCEPT_TRADE:
                    // The native decoder already produces a canonical 0/1 byte.
                    server->AcceptTrade(clientID, wire->m_Accepted != 0);
                    break;
                case PLAYER_TRADE_STOP_TRADE_REQUEST:
                    // Retail passes the packet's player field as the session id; the sending
                    // client's id is unused (06b332bc). The sender, IServerImpl::StopTradeRequest
                    // (06bd8990), stores its argument there: freelancer.exe passes its own id when it
                    // withdraws a request and the other player's id when it declines one.
                    server->StopTradeRequest(wire->m_TargetPlayer);
                    break;
                default:
                    break;
                }
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE):
            {
                const CSetVisitedStatePacket* wire = static_cast<const CSetVisitedStatePacket*>(packet);
                server->SetVisitedState(clientID, wire->m_Data, (int)wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO):
            {
                const CJettisonCargoPacket* wire = static_cast<const CJettisonCargoPacket*>(packet);
                JettisonCargoInfo info;
                wire->GetInfo(info);
                server->JettisonCargo(clientID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS):
            {
                const CActivateThrustersPacket* wire = static_cast<const CActivateThrustersPacket*>(packet);
                ActivateThrustersInfo info;
                wire->GetInfo(info);
                server->ActivateThrusters(clientID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH):
            {
                const CRequestBestPathPacket* wire = static_cast<const CRequestBestPathPacket*>(packet);
                server->RequestBestPath(clientID, wire->m_Data, (int)wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS):
            {
                const CRequestGroupPositionsPacket* wire = static_cast<const CRequestGroupPositionsPacket*>(packet);
                server->RequestGroupPositions(clientID, wire->m_Data, (int)wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS):
            {
                const CRequestPlayerStatsPacket* wire = static_cast<const CRequestPlayerStatsPacket*>(packet);
                server->RequestPlayerStats(clientID, wire->m_Data, (int)wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG):
            {
                const CSetMissionLogPacket* wire = static_cast<const CSetMissionLogPacket*>(packet);
                server->SetMissionLog(clientID, wire->m_Data, (int)wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL):
            {
                const CRequestRankLevelPacket* wire = static_cast<const CRequestRankLevelPacket*>(packet);
                server->RequestRankLevel(clientID, wire->m_Data, (int)wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG):
            {
                const CPopUpDialogPacket* wire = static_cast<const CPopUpDialogPacket*>(packet);
                server->PopUpDialog(clientID, wire->m_Buttons);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE):
            {
                const CSetInterfaceStatePacket* wire = static_cast<const CSetInterfaceStatePacket*>(packet);
                server->SetInterfaceState(clientID, wire->m_Data, (int)wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS):
            {
                const CTractorObjectsPacket* wire = static_cast<const CTractorObjectsPacket*>(packet);
                TractorObjectsInfo info;
                wire->GetInfo(info);
                server->TractorObjects(clientID, info);
                break;
            }
            default:
                break;
            }
        } else if (channel == PACKET_CHANNEL_CLIENT) {
            switch (opcode) {
            case FLPacketOpcode(FLPACKET_CLIENT_LOGIN):
                // Slot 18 - Login
                {
                    const CClientLoginPacket* wire = static_cast<const CClientLoginPacket*>(packet);
                    wchar_t accountName[256];
                    wchar_t password[256];
                    memcpy(accountName, wire->m_AccountName, sizeof(accountName));
                    memcpy(password, wire->m_Password, sizeof(password));
                    const unsigned char createFlag = wire->m_CreateFlag;
                    wcsncpy(g_StaticLoginInfo.accountName, accountName, 0x28);
                    wcsncpy(g_StaticLoginInfo.password, password, 0x10);
                    *reinterpret_cast<unsigned char*>(&g_StaticLoginInfo.createFlag) = createFlag;
                    g_StaticLoginInfo.accountName[39] = L'\0';
                    g_StaticLoginInfo.password[15] = L'\0';
                    server->Login(g_StaticLoginInfo, clientID);
                }
                break;
            case FLPacketOpcode(FLPACKET_CLIENT_MUNCOLLISION):
                // Slot 53 - SPMunitionCollision
                {
                    const CMunitionCollisionPacket* wire = static_cast<const CMunitionCollisionPacket*>(packet);
                    SPMunitionCollisionInfo info;
                    info.projectileArchID = wire->m_ProjectileArchID;
                    info.attackerID = wire->m_AttackerID;
                    info.objectID = wire->m_ObjectID;
                    info.subObjID = wire->m_SubObjID;
                    info.hitPosX = BitCast<unsigned int>(wire->m_HitPosition.x);
                    info.hitPosY = BitCast<unsigned int>(wire->m_HitPosition.y);
                    info.hitPosZ = BitCast<unsigned int>(wire->m_HitPosition.z);
                    server->SPMunitionCollision(info, clientID);
                }
                break;
            case FLPacketOpcode(FLPACKET_CLIENT_REQUESTLAUNCH):
                // Slot 48 - PlayerLaunch
            {
                const CRequestLaunchPacket* wire = static_cast<const CRequestLaunchPacket*>(packet);
                server->PlayerLaunch(wire->m_Value, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_REQUESTCHARINFO):
                // Slot 19 - CharacterInfoReq
                server->CharacterInfoReq(clientID, false);
                break;
            case FLPacketOpcode(FLPACKET_CLIENT_SELECTCHARACTER):
                // Slot 20 - CharacterSelect
            {
                const CSelectCharacterPacket* wire = static_cast<const CSelectCharacterPacket*>(packet);
                server->CharacterSelect(wire->m_CharacterID, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_ENTERBASE):
                // Slot 35 - BaseEnter
            {
                const CEnterBasePacket* wire = static_cast<const CEnterBasePacket*>(packet);
                server->BaseEnter(wire->m_Value, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_REQUESTBASEINFO):
                // Slot 39 - BaseInfoRequest
            {
                const CRequestBaseInfoPacket* wire = static_cast<const CRequestBaseInfoPacket*>(packet);
                // The Server/BaseDB endpoint observes only zero versus nonzero.
                server->BaseInfoRequest(wire->m_ID, clientID, wire->m_Full != 0);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_REQUESTLOCATIONINFO):
                // Slot 40 - LocationInfoRequest
            {
                const CRequestLocationInfoPacket* wire = static_cast<const CRequestLocationInfoPacket*>(packet);
                server->LocationInfoRequest(wire->m_ID, clientID, wire->m_Full != 0);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_GFREQUESTSHIPINFO):
                break;
            case FLPacketOpcode(FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE):
                // Slot 47 - SystemSwitchOutComplete
            {
                const CSystemSwitchOutCompletePacket* wire = static_cast<const CSystemSwitchOutCompletePacket*>(packet);
                server->SystemSwitchOutComplete(wire->m_Value, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_OBJCOLLISION):
                // Slot 55 - SPObjCollision
                {
                    const CObjectCollisionPacket* wire = static_cast<const CObjectCollisionPacket*>(packet);
                    SPObjCollisionInfo info;
                    info.targetObjectID = wire->m_TargetObjectID;
                    info.targetSubObjID = wire->m_TargetSubObjID;
                    info.Pad_0x06 = 0;
                    info.objectID = wire->m_ObjectID;
                    info.subObjID = wire->m_SubObjID;
                    info.damageBits = BitCast<unsigned int>(wire->m_Damage);
                    server->SPObjCollision(info, clientID);
                }
                break;
            case FLPacketOpcode(FLPACKET_CLIENT_EXITBASE):
                // Slot 36 - BaseExit
            {
                const CExitBasePacket* wire = static_cast<const CExitBasePacket*>(packet);
                server->BaseExit(wire->m_Value, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_ENTERLOCATION):
                // Slot 37 - LocationEnter
            {
                const CEnterLocationPacket* wire = static_cast<const CEnterLocationPacket*>(packet);
                server->LocationEnter(wire->m_Value, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_EXITLOCATION):
                // Slot 38 - LocationExit
            {
                const CExitLocationPacket* wire = static_cast<const CExitLocationPacket*>(packet);
                server->LocationExit(wire->m_Value, clientID);
                break;
            }
        
            case FLPacketOpcode(FLPACKET_CLIENT_REQUESTCREATESHIP):
                server->RequestCreateShip(clientID);
                break;
            case FLPacketOpcode(FLPACKET_CLIENT_GFGOODSELL):
            {
                const CGFGoodSellPacket* wire = static_cast<const CGFGoodSellPacket*>(packet);
                GFGoodSellInfo info;
                info.baseID = wire->Field_0x00;
                info.goodID = wire->Field_0x04;
                info.count = wire->Field_0x08;
                server->GFGoodSell(info, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_GFGOODBUY):
            {
                const CGFGoodBuyPacket* wire = static_cast<const CGFGoodBuyPacket*>(packet);
                GFGoodBuyInfo info;
                info.baseID = wire->Field_0x00;
                info.null04 = wire->Field_0x04;
                info.goodID = wire->Field_0x08;
                info.count = wire->Field_0x0c;
                server->GFGoodBuy(info, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_GFSELECTOBJECT):
            {
                const CGFSelectObjectPacket* wire = static_cast<const CGFSelectObjectPacket*>(packet);
                server->GFObjSelect(wire->m_Value, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_MISSIONRESPONSE):
            {
                const CMissionResponsePacket* wire = static_cast<const CMissionResponsePacket*>(packet);
                server->MissionResponse(wire->m_OfferID, wire->m_OfferKind, wire->m_Accepted, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_REQSHIPARCH):
            {
                const CRequestShipArchPacket* wire = static_cast<const CRequestShipArchPacket*>(packet);
                server->ReqShipArch(wire->m_Value, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_REQEQUIPMENT):
            {
                EquipDescList list;
                RPCServerEquipHandle snapshot;
                const CRequestEquipmentPacket* wire = static_cast<const CRequestEquipmentPacket*>(packet);
                wire->ExtractEquipment(&snapshot);
                if (snapshot.m_Records != nullptr)
                {
                    for (std::list<RPCEquipWireRecord*>::const_iterator it = snapshot.m_Records->begin();
                         it != snapshot.m_Records->end(); ++it)
                    {
                        const RPCEquipWireRecord* record = *it;
                        const EquipDesc blankEquip;
                        list.m_Items.push_back(blankEquip);
                        EquipDesc& desc = list.m_Items.back();
                        desc.SetArchID(record->archID);
                        desc.SetCount(record->count);
                        desc.SetStatus(record->health);
                        desc.SetID(record->id);
                        desc.SetEquipped(record->equipped);
                        // Native ignores the record's mission byte here.
                        if (record->hardpointSize != 0)
                        {
                            CacheString hardpoint;
                            hardpoint.m_Value = StringAlloc(record->hardpoint, false);
                            desc.SetHardpoint(hardpoint);
                        }
                        else
                        {
                            desc.MakeInternal();
                        }
                    }
                }
                server->ReqEquipment(list, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_REQCARGO):
            {
                EquipDescList list;
                RPCServerEquipHandle snapshot;
                const CRequestCargoPacket* wire = static_cast<const CRequestCargoPacket*>(packet);
                wire->ExtractEquipment(&snapshot);
                if (snapshot.m_Records != nullptr)
                {
                    for (std::list<RPCEquipWireRecord*>::const_iterator it = snapshot.m_Records->begin();
                         it != snapshot.m_Records->end(); ++it)
                    {
                        const RPCEquipWireRecord* record = *it;
                        const EquipDesc blankEquip;
                        list.m_Items.push_back(blankEquip);
                        EquipDesc& desc = list.m_Items.back();
                        desc.SetArchID(record->archID);
                        desc.SetCount(record->count);
                        desc.SetStatus(record->health);
                        desc.SetID(record->id);
                        desc.SetEquipped(record->equipped);
                        // Native ignores the record's mission byte here.
                        if (record->hardpointSize != 0)
                        {
                            CacheString hardpoint;
                            hardpoint.m_Value = StringAlloc(record->hardpoint, false);
                            desc.SetHardpoint(hardpoint);
                        }
                        else
                        {
                            desc.MakeInternal();
                        }
                    }
                }
                server->ReqCargo(list, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_REQADDITEM):
            {
                const CRequestAddItemPacket* wire = static_cast<const CRequestAddItemPacket*>(packet);
                server->ReqAddItem(wire->m_ArchID, wire->m_Hardpoint, wire->m_Count, wire->m_Health,
                                   wire->m_Mounted, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_REQREMOVEITEM):
            {
                const CRequestRemoveItemPacket* wire = static_cast<const CRequestRemoveItemPacket*>(packet);
                server->ReqRemoveItem((unsigned short)wire->m_EquipID, wire->m_Count, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_REQMODIFYITEM):
            {
                const CRequestModifyItemPacket* wire = static_cast<const CRequestModifyItemPacket*>(packet);
                server->ReqModifyItem((unsigned short)wire->m_EquipID, wire->m_Hardpoint, wire->m_Count,
                                      wire->m_Health, wire->m_Mounted, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_REQSETCASH):
            {
                const CRequestSetCashPacket* wire = static_cast<const CRequestSetCashPacket*>(packet);
                server->ReqSetCash(wire->m_Value, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_REQCHANGECASH):
            {
                const CRequestChangeCashPacket* wire = static_cast<const CRequestChangeCashPacket*>(packet);
                server->ReqChangeCash(wire->m_Value, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_SAVEGAME):
            {
                const CSaveGamePacket* wire = static_cast<const CSaveGamePacket*>(packet);
                server->SaveGame(wire->m_CharacterID, wire->m_Description, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_MINEASTEROID):
            {
                const CMineAsteroidPacket* wire = static_cast<const CMineAsteroidPacket*>(packet);
                Vector position;
                std::memcpy(&position.x, &wire->m_Position.x, sizeof(position.x));
                std::memcpy(&position.y, &wire->m_Position.y, sizeof(position.y));
                std::memcpy(&position.z, &wire->m_Position.z, sizeof(position.z));
                server->MineAsteroid(wire->m_SystemID, position, wire->m_LootID, wire->m_SecondaryLoot,
                                     wire->m_Quantity, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_DBGCREATESHIP):
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
                      "E:\\FL\\Scratch\\Source\\Network\\FLServerPacketHandler.cpp", 0x26a,
                      "FLPACKET_CLIENT_DBGCREATESHIP encountered in release mode");
                break;
            case FLPacketOpcode(FLPACKET_CLIENT_DBGLOADSYSTEM):
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
                      "E:\\FL\\Scratch\\Source\\Network\\FLServerPacketHandler.cpp", 0x217,
                      "FLPACKET_CLIENT_DBGLOADSYSTEM encountered in release mode");
                break;
            case FLPacketOpcode(FLPACKET_CLIENT_DOCK):
            {
                const CDockPacket* wire = static_cast<const CDockPacket*>(packet);
                server->Dock(wire->m_Value, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_DBGDESTROYOBJECT):
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
                      "E:\\FL\\Scratch\\Source\\Network\\FLServerPacketHandler.cpp", 0x1e4,
                      "FLPACKET_CLIENT_DBGDESTROYOBJECT encountered in Final Release mode");
                break;
            case FLPacketOpcode(FLPACKET_CLIENT_TRADERESPONSE):
            {
                const CTradeResponsePacket* wire = static_cast<const CTradeResponsePacket*>(packet);
                server->TradeResponse(wire->m_Data, (int)wire->m_DataSize, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_CARGOSCAN):
            {
                const CCargoScanPacket* wire = static_cast<const CCargoScanPacket*>(packet);
                server->SPScanCargo(wire->Field_0x00, wire->Field_0x04, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_DBGCONSOLE):
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
                      "E:\\FL\\Scratch\\Source\\Network\\FLServerPacketHandler.cpp", 0x204,
                      "FLPACKET_CLIENT_DBGCONSOLE encountered in release mode");
                break;
            case FLPacketOpcode(FLPACKET_CLIENT_DBGFREESYSTEM):
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
                      "E:\\FL\\Scratch\\Source\\Network\\FLServerPacketHandler.cpp", 0x227,
                      "FLPACKET_CLIENT_DBGFREESYSTEM encountered in release mode");
                break;
            case FLPacketOpcode(FLPACKET_CLIENT_SETMANEUVER):
            {
                const CSetManeuverPacket* wire = static_cast<const CSetManeuverPacket*>(packet);
                SetManeuverInfo info;
                info.shipFrom = wire->m_ShipFrom;
                info.objectID = wire->m_ObjectID;
                info.flag = wire->m_Flag;
                server->SetManeuver(clientID, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_DBGRELOCATE_SHIP):
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
                      "E:\\FL\\Scratch\\Source\\Network\\FLServerPacketHandler.cpp", 0x1f5,
                      "FLPACKET_CLIENT_DBGRELOCATE_SHIP encountered in Final Release mode");
                break;
            case FLPacketOpcode(FLPACKET_CLIENT_REQUEST_EVENT):
            {
                const CRequestEventPacket* wire = static_cast<const CRequestEventPacket*>(packet);
                const int signExtendedFlag = (signed char)wire->m_Flag;
                server->RequestEvent((int)wire->m_EventType, wire->m_ShipID, wire->m_TargetID, wire->m_SecondID,
                                     (unsigned long)signExtendedFlag, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_REQUEST_CANCEL):
            {
                const CRequestCancelPacket* wire = static_cast<const CRequestCancelPacket*>(packet);
                const int signExtendedArg3 = (signed char)wire->Field_0x0c;
                server->RequestCancel((int)wire->m_EventType, wire->m_ShipID, wire->m_TargetID,
                                      (unsigned long)signExtendedArg3, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_INTERFACEITEMUSED):
            {
                const CInterfaceItemUsedPacket* wire = static_cast<const CInterfaceItemUsedPacket*>(packet);
                server->InterfaceItemUsed(clientID, wire->m_Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_REQCOLLISIONGROUPS):
            {
                const CRequestCollisionGroupsPacket* wire = static_cast<const CRequestCollisionGroupsPacket*>(packet);
                server->ReqCollisionGroups(wire->m_Groups, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_COMMCOMPLETE):
            {
                const CCommCompletePacket* wire = static_cast<const CCommCompletePacket*>(packet);
                server->CommComplete(wire->Field_0x00, wire->Field_0x04, wire->Field_0x08,
                                     (CommResult)wire->Field_0x0c);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_REQUESTNEWCHARINFO):
                server->NewCharacterInfoReq(clientID);
                break;
            case FLPacketOpcode(FLPACKET_CLIENT_CREATENEWCHAR):
            {
                const CCreateNewCharacterPacket* wire = static_cast<const CCreateNewCharacterPacket*>(packet);
                wcscpy(g_StaticCreateCharacterInfo.name, wire->m_Name);
                g_StaticCreateCharacterInfo.factionID = wire->m_FactionID;
                g_StaticCreateCharacterInfo.baseID = wire->m_BaseID;
                g_StaticCreateCharacterInfo.packageID = wire->m_PackageID;
                g_StaticCreateCharacterInfo.pilotID = wire->m_PilotID;
                server->CreateNewCharacter(g_StaticCreateCharacterInfo, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_DESTROYCHAR):
            {
                const CDestroyCharacterPacket* wire = static_cast<const CDestroyCharacterPacket*>(packet);
                server->DestroyCharacter(wire->m_CharacterID, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_REQHULLSTATUS):
            {
                const CRequestHullStatusPacket* wire = static_cast<const CRequestHullStatusPacket*>(packet);
                server->ReqHullStatus(wire->m_Value, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_GFGOODVAPORIZED):
            {
                const CGFGoodVaporizedPacket* wire = static_cast<const CGFGoodVaporizedPacket*>(packet);
                GFGoodVaporizedInfo info;
                info.Field_0x00 = wire->Field_0x00;
                info.Field_0x04 = wire->Field_0x04;
                info.Field_0x08 = wire->Field_0x08;
                server->GFGoodVaporized(info, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_BADLANDSOBJCOLLISION):
            {
                const CBadlandsObjectCollisionPacket* wire = static_cast<const CBadlandsObjectCollisionPacket*>(packet);
                SPBadLandsObjCollisionInfo info;
                info.badLandsObjID = wire->m_BadLandsObjID;
                info.objectID = wire->m_ObjectID;
                info.subObjID = wire->m_SubObjID;
                server->SPBadLandsObjCollision(info, clientID);
            }
                break;
            case FLPacketOpcode(FLPACKET_CLIENT_LAUNCHCOMPLETE):
            {
                const CLaunchCompletePacket* wire = static_cast<const CLaunchCompletePacket*>(packet);
                server->LaunchComplete(wire->Field_0x00, wire->Field_0x04);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_HAIL):
            {
                const CHailPacket* wire = static_cast<const CHailPacket*>(packet);
                server->Hail(wire->Field_0x00, wire->Field_0x04, wire->Field_0x08);
                break;
            }
        
            case FLPacketOpcode(FLPACKET_CLIENT_REQUEST_USE_ITEM):
            {
                const CRequestUseItemPacket* wire = static_cast<const CRequestUseItemPacket*>(packet);
                SPUseItem info;
                info.objectID = wire->m_ObjectID;
                info.itemID = wire->m_ItemID;
                info.count = wire->m_Count;
                server->SPRequestUseItem(info, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_ABORT_MISSION):
            {
                const CAbortMissionPacket* wire = static_cast<const CAbortMissionPacket*>(packet);
                server->AbortMission(clientID, wire->m_Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_SKIP_AUTOSAVE):
                server->CharacterSkipAutosave(clientID);
                break;
            case FLPacketOpcode(FLPACKET_CLIENT_JUMPINCOMPLETE):
            {
                const CJumpInCompletePacket* wire = static_cast<const CJumpInCompletePacket*>(packet);
                server->JumpInComplete(wire->Field_0x00, wire->Field_0x04);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_REQINVINCIBILITY):
            {
                const CRequestInvincibilityPacket* wire = static_cast<const CRequestInvincibilityPacket*>(packet);
                server->SPRequestInvincibility(wire->m_ShipID, wire->m_Invincible,
                                               (InvincibilityReason)wire->m_Reason, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_MISSIONSAVEB):
            {
                const CMissionSaveBPacket* wire = static_cast<const CMissionSaveBPacket*>(packet);
                server->MissionSaveB(clientID, wire->m_Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_REQDIFFICULTYSCALE):
            {
                const CRequestDifficultyScalePacket* wire = static_cast<const CRequestDifficultyScalePacket*>(packet);
                server->ReqDifficultyScale(wire->m_Value, clientID);
                break;
            }
            case FLPacketOpcode(FLPACKET_CLIENT_RTCDONE):
            {
                const CRTCDonePacket* wire = static_cast<const CRTCDonePacket*>(packet);
                server->RTCDone(clientID, wire->m_Value);
                break;
            }
            default:
                break;
            }
        }
    }
} // namespace

void HandleClientPacket(unsigned int clientID, CDAPacket* packet)
{
    DispatchClientPacket(clientID, packet);
    packet->Release();
}
