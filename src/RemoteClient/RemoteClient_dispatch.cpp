// Dispatch of packets received from remote clients: HandleClientPacket switches on channel and
// opcode, rebuilds the arguments of the call from the packet and calls the matching method of
// the local IServer.
//
// Retail: RemoteClient.dll.

#include <windows.h>
#include "ClientImpl.h"
#include "rpc_packet.h"
#include "../RemoteCommon/remote_packet_codecs.h"
#include "dacom.h"
#include "server_types.h"
#include "server_pub.h"
#include "common_goods.h"

static SLoginInfo g_StaticLoginInfo = {};
static SCreateCharacterInfo g_StaticCreateCharacterInfo = {};

static void DispatchClientPacket(unsigned int clientID, CDAPacket* packet)
{
    IServer* server = RemoteClientGetServer();

    unsigned int channel = packet->GetChannel();
    unsigned int opcode = packet->GetOpcode();

    if (channel == PACKET_CHANNEL_COMMON) {
        switch (opcode) {
        case FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT):
        {
            const CUpdateObjectPacket* wire = static_cast<const CUpdateObjectPacket*>(packet);
            SSPObjUpdateInfo info;
            info.ObjectId = wire->m_ObjectID;
            info.Orientation = wire->m_Orientation;
            info.Position = wire->m_Position;
            info.State = wire->m_State;
            const float* timeSource = &wire->m_UpdateTime;
            const float* throttleSource = &wire->m_Throttle;
            double* timeDestination = &info.Timestamp;
            unsigned int* throttleDestination = &info.ThrottleBits;
            float storedTime;
            float storedThrottle;
            // Preserve both FST float intermediates and the native x87 order.
            __asm {
                mov eax, timeSource
                fld dword ptr [eax]
                fst dword ptr storedTime
                mov eax, throttleSource
                fld dword ptr [eax]
                fst dword ptr storedThrottle
                fxch st(1)
                mov eax, timeDestination
                fstp qword ptr [eax]
                mov eax, throttleDestination
                fstp dword ptr [eax]
            }
            server->SPObjUpdate(info, clientID);
            break;
        }
        case FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON):
        {
            const CFireWeaponPacket* wire = static_cast<const CFireWeaponPacket*>(packet);
            XFireWeaponInfo info;
            info.ObjectId = wire->m_ObjectID;
            info.TargetPos = wire->m_TargetPos;
            info.Hardpoints = wire->m_Hardpoints;
            server->FireWeapon(clientID, info);
            break;
        }
        case FLPacketOpcode(FLPACKET_COMMON_SETTARGET):
        {
            const CSetTargetPacket* wire = static_cast<const CSetTargetPacket*>(packet);
            XSetTarget info;
            info.ObjectId = wire->m_ObjectID;
            info.SubObjId = wire->m_SubObjID;
            info.TargetObjectId = wire->m_TargetID;
            info.TargetSubObjId = wire->m_TargetSubObjID;
            server->SetTarget(clientID, info);
            break;
        }
        case FLPacketOpcode(FLPACKET_COMMON_CHATMSG):
        {
            const CChatMsgPacket* wire = static_cast<const CChatMsgPacket*>(packet);
            RemoteClientGetChatServer()->SubmitChat(
                CHAT_ID(static_cast<unsigned short>(clientID)), wire->m_DataSize,
                wire->m_Data, CHAT_ID(wire->m_TargetID), -1);
            break;
        }
        case FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP):
        {
            const CActivateEquipPacket* wire = static_cast<const CActivateEquipPacket*>(packet);
            XActivateEquip info;
            info.ObjectId = wire->m_ObjectID;
            info.EquipId = wire->m_EquipID;
            info.bActivate = (wire->m_Active != 0);
            server->ActivateEquip(clientID, info);
            break;
        }
        case FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE):
        {
            const CActivateCruisePacket* wire = static_cast<const CActivateCruisePacket*>(packet);
            XActivateCruise info;
            info.ObjectId = wire->m_ObjectID;
            info.bActivate = (wire->m_Active != 0);
            info.bDisruptCruise = (wire->m_DisruptCruise != 0) ? 1u : 0u;
            server->ActivateCruise(clientID, info);
            break;
        }
        case FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE):
        {
            const CGoTradeLanePacket* wire = static_cast<const CGoTradeLanePacket*>(packet);
            XGoTradelane info;
            info.ObjectId = wire->m_ObjectID;
            info.TradelaneRing1 = wire->m_TradelaneRing1;
            info.TradelaneRing2 = wire->m_TradelaneRing2;
            info.bMidLane = (wire->m_MidLane != 0);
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
            server->SetWeaponGroup(clientID, wire->m_Data, static_cast<int>(wire->m_DataSize));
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
                server->SetTradeMoney(clientID, static_cast<unsigned long>(wire->m_Money));
                break;
            case PLAYER_TRADE_ADD_TRADE_EQUIP:
            {
                EquipDesc equip;
                equip.set_arch_id(wire->m_EquipArchID);
                equip.set_count(wire->m_EquipCount);
                equip.set_status(wire->m_EquipHealth);
                equip.set_id(wire->m_EquipID);
                server->AddTradeEquip(clientID, equip);
                break;
            }
            case PLAYER_TRADE_DEL_TRADE_EQUIP:
            {
                EquipDesc equip;
                equip.set_arch_id(wire->m_EquipArchID);
                equip.set_count(wire->m_EquipCount);
                equip.set_id(wire->m_EquipID);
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
            server->SetVisitedState(clientID, wire->m_Data, static_cast<int>(wire->m_DataSize));
            break;
        }
        case FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO):
        {
            const CJettisonCargoPacket* wire = static_cast<const CJettisonCargoPacket*>(packet);
            XJettisonCargo info;
            info.ObjectId = wire->m_ObjectID;
            info.ItemId = wire->m_ItemID;
            info.Count = wire->m_Count;
            server->JettisonCargo(clientID, info);
            break;
        }
        case FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS):
        {
            const CActivateThrustersPacket* wire = static_cast<const CActivateThrustersPacket*>(packet);
            XActivateThrusters info;
            info.ObjectId = wire->m_ObjectID;
            info.bActivate = (wire->m_Active != 0);
            server->ActivateThrusters(clientID, info);
            break;
        }
        case FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH):
        {
            const CRequestBestPathPacket* wire = static_cast<const CRequestBestPathPacket*>(packet);
            server->RequestBestPath(clientID, wire->m_Data, static_cast<int>(wire->m_DataSize));
            break;
        }
        case FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS):
        {
            const CRequestGroupPositionsPacket* wire = static_cast<const CRequestGroupPositionsPacket*>(packet);
            server->RequestGroupPositions(clientID, wire->m_Data, static_cast<int>(wire->m_DataSize));
            break;
        }
        case FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS):
        {
            const CRequestPlayerStatsPacket* wire = static_cast<const CRequestPlayerStatsPacket*>(packet);
            server->RequestPlayerStats(clientID, wire->m_Data, static_cast<int>(wire->m_DataSize));
            break;
        }
        case FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG):
        {
            const CSetMissionLogPacket* wire = static_cast<const CSetMissionLogPacket*>(packet);
            server->SetMissionLog(clientID, wire->m_Data, static_cast<int>(wire->m_DataSize));
            break;
        }
        case FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL):
        {
            const CRequestRankLevelPacket* wire = static_cast<const CRequestRankLevelPacket*>(packet);
            server->RequestRankLevel(clientID, wire->m_Data, static_cast<int>(wire->m_DataSize));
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
            server->SetInterfaceState(clientID, wire->m_Data, static_cast<int>(wire->m_DataSize));
            break;
        }
        case FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS):
        {
            const CTractorObjectsPacket* wire = static_cast<const CTractorObjectsPacket*>(packet);
            XTractorObjects info;
            info.ObjectId = wire->m_ObjectID;
            info.TractorEquipId = wire->m_TractorEquipID;
            info.TargetIds = wire->m_TargetIDs;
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
                wcsncpy(g_StaticLoginInfo.AccountName, accountName, 0x28);
                wcsncpy(g_StaticLoginInfo.Password, password, 0x10);
                *reinterpret_cast<unsigned char*>(&g_StaticLoginInfo.CreateFlag) = createFlag;
                g_StaticLoginInfo.AccountName[39] = L'\0';
                g_StaticLoginInfo.Password[15] = L'\0';
                server->Login(g_StaticLoginInfo, clientID);
            }
            break;
        case FLPacketOpcode(FLPACKET_CLIENT_MUNCOLLISION):
            // Slot 53 - SPMunitionCollision
            {
                const CMunitionCollisionPacket* wire = static_cast<const CMunitionCollisionPacket*>(packet);
                SSPMunitionCollisionInfo info;
                info.ProjectileArchId = wire->m_ProjectileArchID;
                info.AttackerId = wire->m_AttackerID;
                info.ObjectId = wire->m_ObjectID;
                info.SubObjId = wire->m_SubObjID;
                std::memcpy(&info.HitPosX, &wire->m_HitPosition.x, 4u);
                std::memcpy(&info.HitPosY, &wire->m_HitPosition.y, 4u);
                std::memcpy(&info.HitPosZ, &wire->m_HitPosition.z, 4u);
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
                SSPObjCollisionInfo info;
                info.TargetObjectId = wire->m_TargetObjectID;
                info.TargetSubObjId = wire->m_TargetSubObjID;
                info.Pad_0x06 = 0;
                info.ObjectId = wire->m_ObjectID;
                info.SubObjId = wire->m_SubObjID;
                std::memcpy(&info.DamageBits, &wire->m_Damage, 4u);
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
            SGFGoodSellInfo info;
            info.BaseId = wire->Field_0x00;
            info.GoodId = wire->Field_0x04;
            info.Count = wire->Field_0x08;
            server->GFGoodSell(info, clientID);
            break;
        }
        case FLPacketOpcode(FLPACKET_CLIENT_GFGOODBUY):
        {
            const CGFGoodBuyPacket* wire = static_cast<const CGFGoodBuyPacket*>(packet);
            SGFGoodBuyInfo info;
            info.BaseId = wire->Field_0x00;
            info.Null04 = wire->Field_0x04;
            info.GoodId = wire->Field_0x08;
            info.Count = wire->Field_0x0c;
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
            CRPCServerEquipHandle snapshot;
            const CRequestEquipmentPacket* wire = static_cast<const CRequestEquipmentPacket*>(packet);
            wire->ExtractEquipment(&snapshot);
            if (snapshot.m_Records != nullptr)
            {
                for (std::list<RPCServerEquipRecord*>::const_iterator it = snapshot.m_Records->begin();
                     it != snapshot.m_Records->end(); ++it)
                {
                    const RPCServerEquipRecord* record = *it;
                    const EquipDesc blankEquip;
                    list.Items.push_back(blankEquip);
                    EquipDesc& desc = list.Items.back();
                    desc.set_arch_id(record->archID);
                    desc.set_count(record->count);
                    desc.set_status(record->health);
                    desc.set_id(record->id);
                    desc.set_equipped(record->equipped);
                    // Native ignores the record's mission byte here.
                    if (record->hardpointSize != 0)
                    {
                        CacheString hardpoint;
                        hardpoint.Value = StringAlloc(record->hardpoint, false);
                        desc.set_hardpoint(hardpoint);
                    }
                    else
                    {
                        desc.make_internal();
                    }
                }
            }
            server->ReqEquipment(list, clientID);
            break;
        }
        case FLPacketOpcode(FLPACKET_CLIENT_REQCARGO):
        {
            EquipDescList list;
            CRPCServerEquipHandle snapshot;
            const CRequestCargoPacket* wire = static_cast<const CRequestCargoPacket*>(packet);
            wire->ExtractEquipment(&snapshot);
            if (snapshot.m_Records != nullptr)
            {
                for (std::list<RPCServerEquipRecord*>::const_iterator it = snapshot.m_Records->begin();
                     it != snapshot.m_Records->end(); ++it)
                {
                    const RPCServerEquipRecord* record = *it;
                    const EquipDesc blankEquip;
                    list.Items.push_back(blankEquip);
                    EquipDesc& desc = list.Items.back();
                    desc.set_arch_id(record->archID);
                    desc.set_count(record->count);
                    desc.set_status(record->health);
                    desc.set_id(record->id);
                    desc.set_equipped(record->equipped);
                    // Native ignores the record's mission byte here.
                    if (record->hardpointSize != 0)
                    {
                        CacheString hardpoint;
                        hardpoint.Value = StringAlloc(record->hardpoint, false);
                        desc.set_hardpoint(hardpoint);
                    }
                    else
                    {
                        desc.make_internal();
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
            server->ReqRemoveItem(static_cast<unsigned short>(wire->m_EquipID), wire->m_Count, clientID);
            break;
        }
        case FLPacketOpcode(FLPACKET_CLIENT_REQMODIFYITEM):
        {
            const CRequestModifyItemPacket* wire = static_cast<const CRequestModifyItemPacket*>(packet);
            server->ReqModifyItem(static_cast<unsigned short>(wire->m_EquipID), wire->m_Hardpoint, wire->m_Count,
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
            std::memcpy(&position.x, &wire->m_Position.x, 4u);
            std::memcpy(&position.y, &wire->m_Position.y, 4u);
            std::memcpy(&position.z, &wire->m_Position.z, 4u);
            server->MineAsteroid(wire->m_SystemID, position, wire->m_LootID, wire->m_SecondaryLoot,
                                 wire->m_Quantity, clientID);
            break;
        }
        case FLPacketOpcode(FLPACKET_CLIENT_DBGCREATESHIP):
            FDUMP(kFdumpError, "%s(%d) : *** ERROR: %s",
                  "E:\\FL\\Scratch\\Source\\Network\\FLServerPacketHandler.cpp", 0x26a,
                  "FLPACKET_CLIENT_DBGCREATESHIP encountered in release mode");
            break;
        case FLPacketOpcode(FLPACKET_CLIENT_DBGLOADSYSTEM):
            FDUMP(kFdumpError, "%s(%d) : *** ERROR: %s",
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
            FDUMP(kFdumpError, "%s(%d) : *** ERROR: %s",
                  "E:\\FL\\Scratch\\Source\\Network\\FLServerPacketHandler.cpp", 0x1e4,
                  "FLPACKET_CLIENT_DBGDESTROYOBJECT encountered in Final Release mode");
            break;
        case FLPacketOpcode(FLPACKET_CLIENT_TRADERESPONSE):
        {
            const CTradeResponsePacket* wire = static_cast<const CTradeResponsePacket*>(packet);
            server->TradeResponse(wire->m_Data, static_cast<int>(wire->m_DataSize), clientID);
            break;
        }
        case FLPacketOpcode(FLPACKET_CLIENT_CARGOSCAN):
        {
            const CCargoScanPacket* wire = static_cast<const CCargoScanPacket*>(packet);
            server->SPScanCargo(wire->Field_0x00, wire->Field_0x04, clientID);
            break;
        }
        case FLPacketOpcode(FLPACKET_CLIENT_DBGCONSOLE):
            FDUMP(kFdumpError, "%s(%d) : *** ERROR: %s",
                  "E:\\FL\\Scratch\\Source\\Network\\FLServerPacketHandler.cpp", 0x204,
                  "FLPACKET_CLIENT_DBGCONSOLE encountered in release mode");
            break;
        case FLPacketOpcode(FLPACKET_CLIENT_DBGFREESYSTEM):
            FDUMP(kFdumpError, "%s(%d) : *** ERROR: %s",
                  "E:\\FL\\Scratch\\Source\\Network\\FLServerPacketHandler.cpp", 0x227,
                  "FLPACKET_CLIENT_DBGFREESYSTEM encountered in release mode");
            break;
        case FLPacketOpcode(FLPACKET_CLIENT_SETMANEUVER):
        {
            const CSetManeuverPacket* wire = static_cast<const CSetManeuverPacket*>(packet);
            XSetManeuver info;
            info.ShipFrom = wire->m_ShipFrom;
            info.ObjectId = wire->m_ObjectID;
            info.Flag = wire->m_Flag;
            server->SetManeuver(clientID, info);
            break;
        }
        case FLPacketOpcode(FLPACKET_CLIENT_DBGRELOCATE_SHIP):
            FDUMP(kFdumpError, "%s(%d) : *** ERROR: %s",
                  "E:\\FL\\Scratch\\Source\\Network\\FLServerPacketHandler.cpp", 0x1f5,
                  "FLPACKET_CLIENT_DBGRELOCATE_SHIP encountered in Final Release mode");
            break;
        case FLPacketOpcode(FLPACKET_CLIENT_REQUEST_EVENT):
        {
            const CRequestEventPacket* wire = static_cast<const CRequestEventPacket*>(packet);
            const int signExtendedFlag = static_cast<signed char>(wire->m_Flag);
            server->RequestEvent(static_cast<int>(wire->m_EventType), wire->m_ShipID, wire->m_TargetID, wire->m_SecondID,
                                 static_cast<unsigned long>(signExtendedFlag), clientID);
            break;
        }
        case FLPacketOpcode(FLPACKET_CLIENT_REQUEST_CANCEL):
        {
            const CRequestCancelPacket* wire = static_cast<const CRequestCancelPacket*>(packet);
            const int signExtendedArg3 = static_cast<signed char>(wire->Field_0x0c);
            server->RequestCancel(static_cast<int>(wire->m_EventType), wire->m_ShipID, wire->m_TargetID,
                                  static_cast<unsigned long>(signExtendedArg3), clientID);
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
                                 static_cast<CommResult>(wire->Field_0x0c));
            break;
        }
        case FLPacketOpcode(FLPACKET_CLIENT_REQUESTNEWCHARINFO):
            server->NewCharacterInfoReq(clientID);
            break;
        case FLPacketOpcode(FLPACKET_CLIENT_CREATENEWCHAR):
        {
            const CCreateNewCharacterPacket* wire = static_cast<const CCreateNewCharacterPacket*>(packet);
            wcscpy(g_StaticCreateCharacterInfo.Name, wire->m_Name);
            g_StaticCreateCharacterInfo.FactionId = wire->m_FactionID;
            g_StaticCreateCharacterInfo.BaseId = wire->m_BaseID;
            g_StaticCreateCharacterInfo.PackageId = wire->m_PackageID;
            g_StaticCreateCharacterInfo.PilotId = wire->m_PilotID;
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
            SGFGoodVaporizedInfo info;
            info.Field_0x00 = wire->Field_0x00;
            info.Field_0x04 = wire->Field_0x04;
            info.Field_0x08 = wire->Field_0x08;
            server->GFGoodVaporized(info, clientID);
            break;
        }
        case FLPacketOpcode(FLPACKET_CLIENT_BADLANDSOBJCOLLISION):
        {
            const CBadlandsObjectCollisionPacket* wire = static_cast<const CBadlandsObjectCollisionPacket*>(packet);
            SSPBadLandsObjCollisionInfo info;
            info.BadLandsObjId = wire->m_BadLandsObjID;
            info.ObjectId = wire->m_ObjectID;
            info.SubObjId = wire->m_SubObjID;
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
            SSPUseItem info;
            info.ObjectId = wire->m_ObjectID;
            info.ItemId = wire->m_ItemID;
            info.Count = wire->m_Count;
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
                                           static_cast<InvincibilityReason>(wire->m_Reason), clientID);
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

void HandleClientPacket(unsigned int clientID, CDAPacket* packet)
{
    DispatchClientPacket(clientID, packet);
    packet->Release();
}
