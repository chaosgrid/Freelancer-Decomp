// The client's IClientImpl slots outside IClientS.cpp: the calls the server makes into the
// client for the game-flow mirror, the player state, the login and the chat client.
//
// The groups are the game-flow mirror forwards, the player-state block (reputation, missions,
// stats, trade, the player list and the chat client), the login forwards and three shared stubs.
//
// Retail: freelancer.exe, class IClientImpl.

#include "Freelancer/IClientImpl.h"

#include "NeuroNet/Missions/BestPath.h"
#include "Core/Player.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Common/ScriptBehavior.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Common/FLIDMaker.h"
#include "Common/Reputation.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Space/HUD/HUDTarget.h"
#include "LoginMgr.h"
#include "GameFlow/LocationController.h"
#include "Common/MiscUtil.h"
#include "NeuroNet/Missions/NNMissionVendor.h"
#include "NeuroNet/NNModal.h"
#include "NeuroNet/Missions/NNStoryStar.h"
#include "NeuroNet/Economy/NNTrade.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "RPC/IClientArgs.h"
#include "ServerConnect.h"
#include "Interface/WinFactory.h"
#include "Port/BitCast.h"

#include <list>
#include <map>
#include <stdint.h>
#include <string>
#include <string.h>
#include <utility>

// Variables local to this file.
namespace
{
    // Touched only by SendCommonPlayerTradeRequestTrade / SendCommonPlayerTradeStopTradeRequest:
    // incremented per trade request announced, decremented per withdrawal, even when the ship is
    // not found. Nothing reads it otherwise.
    int g_PendingTradeRequestCount = 0;

    // Player id -> name. Only SendServerPlayerListAdd / SendServerPlayerListRemove touch it;
    // nothing reads it.
    std::map<unsigned, std::wstring> g_PlayerListNames;
} // namespace

// Run by the static initializer of g_Client.
// Retail: 0x005b0840
IClientImpl::IClientImpl()
    : Field_0x08(0)
{
}

// ---------------------------------------------------------------------------------------------
// Shared stubs
// ---------------------------------------------------------------------------------------------

// A stub the original shares with other functions.
// Retail: 0x0052fba0
bool IClientImpl::Startup(unsigned int /*maxPlayers*/, unsigned int /*port*/)
{
    return true;
}

// A no-op the original shares with other functions.
// Retail: 0x00401e90
void IClientImpl::Shutdown()
{
}

// A stub the original shares with other functions.
// Retail: 0x0051ca40
int IClientImpl::Update()
{
    return 1;
}

// ---------------------------------------------------------------------------------------------
// Login forwards to g_LoginMgr
// ---------------------------------------------------------------------------------------------

// Sets g_ServerConnected, then forwards to CLoginMgr::OnConnectResponse.
// Retail: 0x005a81f0
void IClientImpl::OnConnect(unsigned int clientID)
{
    g_ServerConnected = true;
    g_LoginMgr.OnConnectResponse(clientID);
}

// Forwards to CLoginMgr::OnLoginResponse; the second argument points at the response, whose
// first byte is the login status.
// Retail: 0x005a8210
void IClientImpl::SendServerLoginResponse(unsigned int clientID, const unsigned char& status)
{
    g_LoginMgr.OnLoginResponse(clientID, &status);
}

// FLPACKET_SERVER_CHARACTERINFO: the character list for the login manager.
// Retail: 0x005a8220
void IClientImpl::SendServerCharacterInfo(unsigned int /*clientID*/, const CharacterSet& characters)
{
    CharacterSelectReceiveCharacterInfo(characters);
}

// Forwards to CLoginMgr::OnCharacterSelectResponse.
// Retail: 0x005a8240
void IClientImpl::SendServerCharSelectVerified(unsigned int /*clientID*/,
                                               const ServerCharSelectVerifiedInfo& info)
{
    g_LoginMgr.OnCharacterSelectResponse(info);
}

// ---------------------------------------------------------------------------------------------
// Player state
// ---------------------------------------------------------------------------------------------

// Retail: 0x005a5a60
void IClientImpl::DisconnectClient(unsigned int /*clientID*/)
{
    if (SinglePlayer())
    {
        return;
    }
    SetPlayerConnectionID(0);
    if (g_ServerConnected)
    {
        g_ServerDisconnected = true;
    }
}

// ---------------------------------------------------------------------------------------------
// Game-flow mirror forwards, most of them to the LocationController
// ---------------------------------------------------------------------------------------------

// FLPACKET_SERVER_SETSHIPARCH.
// Retail: 0x00437510
void IClientImpl::SendServerSetShipArch(unsigned int /*clientID*/, unsigned int shipArchID)
{
    SetPlayerShipArchetypeID(shipArchID);
}

// FLPACKET_SERVER_SETHULLSTATUS.
// Retail: 0x00437520
void IClientImpl::SendServerSetHullStatus(unsigned int /*clientID*/, float hullStatus)
{
    SetPlayerHealthScale(hullStatus);
}

// FLPACKET_SERVER_SETCOLLISIONGROUPS (Server.dll hands over &PlayerData::CollisionGroups).
// Retail: 0x00437530
void IClientImpl::SendServerSetCollisionGroups(unsigned int /*clientID*/,
                                               const std::list<CollisionGroupDesc>& groups)
{
    SyncPlayerCollisionGroupList(groups);
}

// FLPACKET_SERVER_SETEQUIPMENT, through a temporary EquipDescList.
// Retail: 0x00437540
void IClientImpl::SendServerSetEquipment(unsigned int /*clientID*/, const EquipDescVector& equipment)
{
    EquipDescList const received(equipment);
    SyncPlayerEquipDescList(received);
}

// FLPACKET_SERVER_SETADDITEM; the callee reads only the EquipDesc.
// Retail: 0x004375e0
void IClientImpl::SendServerSetAddItem(unsigned int /*clientID*/, int addResult, const EquipDesc& item)
{
    AddPlayerEquip((unsigned char)addResult, &item);
}

// FLPACKET_SERVER_SETREMOVEITEM. The callee never reads its first argument.
// Retail: 0x00437600
void IClientImpl::SendServerSetRemoveItem(unsigned int /*clientID*/, int removeResult, unsigned short itemID,
                                          int count)
{
    RemovePlayerEquip((unsigned char)removeResult, itemID, count);
}

// FLPACKET_SERVER_SETSTARTROOM.
// Retail: 0x00437620
void IClientImpl::SendServerSetStartRoom(unsigned int /*clientID*/, unsigned int baseID, unsigned int roomID)
{
    SetClientLocationBaseStartLocation(baseID, roomID);
}

// FLPACKET_SERVER_GFDESTROYCHARACTER does nothing.
// Retail: 0x004376e0
void IClientImpl::SendServerGFDestroyCharacter(unsigned int /*clientID*/, unsigned int /*roomID*/,
                                               unsigned int /*key*/)
{
}

// FLPACKET_SERVER_GFUPDATECHAR: the unmarshalled character into its room.
// Retail: 0x00437640
void IClientImpl::SendServerGFUpdateChar(unsigned int /*clientID*/, const unsigned char* data,
                                         unsigned int size)
{
    MarshalBuffer buffer;
    buffer.UseReadBuffer(data, (int)size);
    CharacterProperties properties;
    properties.Unmarshal(&buffer);
    UpsertClientLocationRoomCharacter(properties);
}

// FLPACKET_SERVER_GFCOMPLETECHARLIST.
// Retail: 0x00437700
void IClientImpl::SendServerGFCompleteCharList(unsigned int /*clientID*/, unsigned int roomID)
{
    SetClientLocationRoomCharactersComplete(roomID);
}

// FLPACKET_SERVER_GFSCRIPTBEHAVIOR: as SendServerGFUpdateChar with a ScriptBehavior.
// Retail: 0x00437720
void IClientImpl::SendServerGFScriptBehavior(unsigned int /*clientID*/, const unsigned char* data,
                                             unsigned int size)
{
    MarshalBuffer buffer;
    buffer.UseReadBuffer(data, (int)size);
    ScriptBehavior behavior;
    behavior.Unmarshal(&buffer);
    UpsertClientLocationRoomScriptBehavior(behavior);
}

// FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR.
// Retail: 0x004377c0
void IClientImpl::SendServerGFDestroyScriptBehavior(unsigned int /*clientID*/, unsigned int roomID,
                                                    unsigned int behaviorID)
{
    EraseClientLocationRoomScriptBehavior(roomID, behaviorID);
}

// FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST.
// Retail: 0x004377e0
void IClientImpl::SendServerGFCompleteScriptBehaviorList(unsigned int /*clientID*/, unsigned int roomID)
{
    SetClientLocationRoomScriptBehaviorsComplete(roomID);
}

// FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT: as SendServerGFUpdateChar with AmbientScriptProperties.
// Retail: 0x00437800
void IClientImpl::SendServerGFUpdateAmbientScript(unsigned int /*clientID*/, const unsigned char* data,
                                                  unsigned int size)
{
    MarshalBuffer buffer;
    buffer.UseReadBuffer(data, (int)size);
    AmbientScriptProperties properties;
    properties.Unmarshal(&buffer);
    UpsertClientLocationRoomAmbientScript(properties);
}

// FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT.
// Retail: 0x00437890
void IClientImpl::SendServerGFDestroyAmbientScript(unsigned int /*clientID*/, unsigned int roomID,
                                                   unsigned int key)
{
    EraseClientLocationRoomAmbientScript(roomID, key);
}

// FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST.
// Retail: 0x004378b0
void IClientImpl::SendServerGFCompleteAmbientScriptList(unsigned int /*clientID*/, unsigned int roomID)
{
    SetClientLocationRoomAmbientScriptsComplete(roomID);
}

// FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER: the base runtime's MissionVendorProperties erase.
// Retail: 0x004378d0
void IClientImpl::SendServerGFDestroyMissionComputer(unsigned int /*clientID*/, unsigned int baseID,
                                                     unsigned int key)
{
    EraseClientLocationBaseMissionOffer(baseID, key);
}

// FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER: as SendServerGFUpdateChar with
// MissionVendorProperties, upserted into the base runtime's mission offers.
// Retail: 0x004378f0
void IClientImpl::SendServerGFUpdateMissionComputer(unsigned int /*clientID*/, const unsigned char* data,
                                                    unsigned int size)
{
    MarshalBuffer buffer;
    buffer.UseReadBuffer(data, (int)size);
    MissionVendorProperties properties;
    properties.Unmarshal(&buffer);
    UpsertClientLocationBaseMissionOffer(properties);
}

// FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST: marks the base's mission list complete.
// Retail: 0x00437990
void IClientImpl::SendServerGFCompleteMissionComputerList(unsigned int /*clientID*/, unsigned int baseID)
{
    SetClientLocationBaseMissionListComplete(baseID);
}

// FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE.
// Retail: 0x004379b0
void IClientImpl::SendServerGFMissionVendorAcceptance(unsigned int /*clientID*/, const unsigned char* data,
                                                      unsigned int size)
{
    MarshalBuffer buffer;
    buffer.UseReadBuffer(data, (int)size);
    MissionVendorAcceptanceInfo acceptance;
    acceptance.Unmarshal(&buffer);
    CNNMissionVendor::OnAcceptResult(acceptance);
}

// FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY.
// Retail: 0x00437a40
void IClientImpl::SendServerGFMissionVendorWhyEmpty(unsigned int /*clientID*/, unsigned int reason)
{
    g_MissionVendorNoMissionsReason = (MVEmptyReason)reason;
}

// FLPACKET_SERVER_GFDESTROYNEWSBROADCAST: the base runtime's NewsBroadcastProperties erase.
// Retail: 0x00437a50
void IClientImpl::SendServerGFDestroyNewsBroadcast(unsigned int /*clientID*/, unsigned int baseID,
                                                   unsigned int key)
{
    EraseClientLocationBaseNews(baseID, key);
}

// FLPACKET_SERVER_GFUPDATENEWSBROADCAST: as SendServerGFUpdateChar with
// NewsBroadcastProperties, upserted into the base runtime's news.
// Retail: 0x00437a70
void IClientImpl::SendServerGFUpdateNewsBroadcast(unsigned int /*clientID*/, const unsigned char* data,
                                                  unsigned int size)
{
    MarshalBuffer buffer;
    buffer.UseReadBuffer(data, (int)size);
    NewsBroadcastProperties properties;
    properties.Unmarshal(&buffer);
    UpsertClientLocationBaseNews(properties);
}

// FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST: marks the base's news list complete.
// Retail: 0x00437b10
void IClientImpl::SendServerGFCompleteNewsBroadcastList(unsigned int /*clientID*/, unsigned int baseID)
{
    SetClientLocationBaseNewsListComplete(baseID);
}

// Forwards to IServer::MissionSaveB.
// Retail: 0x00437b30
void IClientImpl::SendServerMissionSaveA(unsigned int clientID, unsigned long missionID)
{
    GetLocalServerInterface()->MissionSaveB(clientID, missionID);
}

// ---------------------------------------------------------------------------------------------
// Reputation / mission / stats
// ---------------------------------------------------------------------------------------------

// FLPACKET_SERVER_SETREPUTATION.
// Retail: 0x005a5ac0
void IClientImpl::SendServerSetReputation(unsigned int /*clientID*/, const ServerSetReputationInfo& info)
{
    if (!SinglePlayer())
    {
        Reputation::Vibe::EnsureExists(info.VibeHandle);
        Reputation::Vibe::SetAttitudeTowardsPlayer(info.VibeHandle, info.Attitude);
        Reputation::Vibe::SetAffiliation(info.VibeHandle, info.Affiliation, false);
        return;
    }
    wchar_t const* displayName = info.DisplayName;
    wchar_t printed[0x18];
    if (info.NameB.GetMadLibID() != 0)
    {
        info.NameB.Sprintf(printed, 0x18);
        displayName = printed;
    }
    // As in the original, the rank starts as the bits of the info pointer, and that value stays
    // when GetRank leaves the rank alone.
    unsigned rank = (unsigned)reinterpret_cast<uintptr_t>(&info);
    Reputation::Vibe::GetRank(info.VibeHandle, rank);
    Reputation::Vibe::Set(info.VibeHandle, info.Affiliation, rank, info.RelationCount,
                          info.Relations, info.NameA, info.NameB, displayName);
}

// FLPACKET_SERVER_ADJUSTATTITUDE. The vibe goes by reference to the record's own VibeHandle,
// hence the int view of that unsigned field.
// Retail: 0x005a5a90
void IClientImpl::SendServerAdjustAttitude(unsigned int /*clientID*/, const PayloadServerAdjustAttitude& info)
{
    int const playerVibe = GetPlayerRepVibe();
    Reputation::Vibe::AdjustAttitude(*reinterpret_cast<int const*>(&info.VibeHandle), playerVibe,
                                     info.Attitude);
}

// FLPACKET_SERVER_SET_MISSION_MESSAGE.
// Retail: 0x005a5ba0
void IClientImpl::SendServerSetMissionMessage(const unsigned int& /*clientID*/, const SetMissionMessageInfo& message)
{
    StoryStarOnMissionMessage(&message.Text, (int)message.Type);
}

// FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE, body in BestPath.cpp.
// Retail: 0x005a5b60
void IClientImpl::SendServerReplaceMissionObjective(const unsigned int& /*clientID*/,
                                                    const ServerReplaceMissionObjectiveInfo& info)
{
    BestPathReplaceObjective(&info);
}

// FLPACKET_SERVER_SETMISSIONOBJECTIVES, body in BestPath.cpp.
// Retail: 0x005a5bc0
void IClientImpl::SendServerSetMissionObjectives(const unsigned int& /*clientID*/,
                                                 const ServerSetMissionObjectivesInfo& info)
{
    BestPathSetObjectives(&info);
}

// FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE, body in BestPath.cpp.
// Retail: 0x005a5e80
void IClientImpl::SendServerSetMissionObjectiveState(const unsigned int& /*clientID*/,
                                                     const ServerMissionObjectiveStateInfo& info)
{
    BestPathSetObjectiveState(&info);
}

// FLPACKET_SERVER_MARKOBJ: the object in bucket 1, else 2, else 7; when found, its watch-list
// flag is set for the player's connection.
// Retail: 0x005a5ed0
void IClientImpl::SendServerMarkObj(const unsigned int& /*clientID*/, unsigned int objectID, int markType)
{
    CClientGameobj* found = ClientObjDB_FindObject(objectID, 1);
    if (found == nullptr)
    {
        found = ClientObjDB_FindObject(objectID, 2);
        if (found == nullptr)
        {
            found = ClientObjDB_FindObject(objectID, 7);
            if (found == nullptr)
            {
                return;
            }
        }
    }
    static_cast<CClientSimpleGameobj*>(found)->SetWatchListed(
        (int)GetPlayerConnectionID(), markType);
}

// FLPACKET_SERVER_CFGINTERFACENOTIFICATION: "target_window" sets the target window
// notification, "status_window" the status window one. Param is read as float bits; Enable is
// unread.
// Retail: 0x005a5f20
void IClientImpl::SendServerCfgInterfaceNotification(const unsigned int& /*clientID*/,
                                                     const PayloadServerCfgInterfaceNotification& info)
{
    unsigned int const targetWindow = MakeID("target_window");
    unsigned int const statusWindow = MakeID("status_window");
    if (info.NotifType == targetWindow)
    {
        SetTargetWindowNotification(BitCast<float>(info.Param));
        return;
    }
    if (info.NotifType == statusWindow)
    {
        SetStatusWindowNotification(BitCast<float>(info.Param));
    }
}

// FLPACKET_SERVER_SETCASH.
// Retail: 0x005a5f70
void IClientImpl::SendServerSetCash(const unsigned int& /*clientID*/, int cash)
{
    SetPlayerCredits((unsigned)cash, 0);
}

// FLPACKET_SERVER_SETNUMKILLS.
// Retail: 0x005a5f90
void IClientImpl::SendServerSetNumKills(const unsigned int& /*clientID*/, int numKills)
{
    SetPlayerNumKills((unsigned)numKills);
}

// FLPACKET_SERVER_SETMISSIONSUCCESSES.
// Retail: 0x005a5fa0
void IClientImpl::SendServerSetMissionSuccesses(const unsigned int& /*clientID*/, int numSuccesses)
{
    SetPlayerMissionSuccesses((unsigned)numSuccesses);
}

// FLPACKET_SERVER_SETMISSIONFAILURES.
// Retail: 0x005a5fb0
void IClientImpl::SendServerSetMissionFailures(const unsigned int& /*clientID*/, int numFailures)
{
    SetPlayerMissionFailures((unsigned)numFailures);
}

// ---------------------------------------------------------------------------------------------
// Player trade, FLPACKET_COMMON_PLAYER_TRADE on NN_Trade
// ---------------------------------------------------------------------------------------------

// The factory result is not kept (the NN_Trade constructor stores g_NNTrade), and g_NNTrade is
// not tested for null, as in the original.
// Retail: 0x005a5fc0
void IClientImpl::SendCommonPlayerTradeInitiateTrade(unsigned int /*clientID*/, unsigned int shipID)
{
    NNMainButtonOnModalOpen();
    WinFactoryCreate("NN_Trade", "NN_Trade", nullptr, nullptr);
    Vector const where = {0.0f, 0.35f, -1.4f};
    g_NNTrade->SetPosition(&where);
    g_NNTrade->ShowAndActivate();
    g_NNTrade->SetTarget(shipID);
    ChatGroupTradeRequestRemoved(shipID);
}

// A completed trade (Reason == 1) re-syncs the ship's cargo with the
// player's equipment list; neither narrowed pointer is tested for null, as in the original.
// Retail: 0x005a6070
void IClientImpl::SendCommonPlayerTradeTerminateTrade(unsigned int /*clientID*/, int reason)
{
    if (g_NNTrade != nullptr)
    {
        if (reason == 1)
        {
            CClientGameobj* const found = ClientObjDB_FindObject(GetPlayerCharacterID(), 1);
            if (found != nullptr)
            {
                CClientGameobj* const ship = (found->GetManagerKind() == ClientGameobjKind::SHIP) ? found : nullptr;
                CObject* const obj = ship->GetObject();
                CEqObj* const eq = ObjectCast<CEqObj>(obj, CObject::CLASS_SHIP);
                eq->SyncCargo(GetPlayerEquipDescList());
            }
        }
        g_NNTrade->SetProperty(WIN_MSG_HIDE, 0, 0);
    }
    g_TradeRequested = 0;
}

// Retail: 0x005a6040
void IClientImpl::SendCommonPlayerTradeAcceptTrade(unsigned int /*clientID*/, unsigned int shipID, bool accepted)
{
    if (g_NNTrade == nullptr)
    {
        return;
    }
    if (shipID != GetPlayerCharacterID())
    {
        g_NNTrade->SetTargetAccepted((unsigned char)accepted);
    }
    else
    {
        g_NNTrade->SetPlayerAccepted((unsigned char)accepted);
    }
}

// Either way both "accepted" texts drop back to red.
// Retail: 0x005a6100
void IClientImpl::SendCommonPlayerTradeSetTradeMoney(unsigned int /*clientID*/, unsigned int shipID,
                                                     unsigned long money)
{
    if (g_NNTrade == nullptr)
    {
        return;
    }
    if (shipID != GetPlayerCharacterID())
    {
        g_NNTrade->SetTargetMoney((int)money);
    }
    g_NNTrade->SetTargetAccepted(0);
    g_NNTrade->SetPlayerAccepted(0);
}

// As SendCommonPlayerTradeSetTradeMoney, with the item the other player offered.
// Retail: 0x005a6140
void IClientImpl::SendCommonPlayerTradeAddTradeEquip(unsigned int /*clientID*/, unsigned int shipID,
                                                     const EquipDesc& item)
{
    if (g_NNTrade == nullptr)
    {
        return;
    }
    if (shipID != GetPlayerCharacterID())
    {
        g_NNTrade->AddTargetItem(&item);
    }
    g_NNTrade->SetTargetAccepted(0);
    g_NNTrade->SetPlayerAccepted(0);
}

// As SendCommonPlayerTradeSetTradeMoney, with the item the other player took back.
// Retail: 0x005a6180
void IClientImpl::SendCommonPlayerTradeDelTradeEquip(unsigned int /*clientID*/, unsigned int shipID,
                                                     const EquipDesc& item)
{
    if (g_NNTrade == nullptr)
    {
        return;
    }
    if (shipID != GetPlayerCharacterID())
    {
        g_NNTrade->RemoveTargetItem(&item);
    }
    g_NNTrade->SetTargetAccepted(0);
    g_NNTrade->SetPlayerAccepted(0);
}

// SHIP_FLAG_TRADE_REQUEST marks a ship with a pending trade request, queued on NN_GroupControl.
// Retail: 0x005a61c0
void IClientImpl::SendCommonPlayerTradeRequestTrade(unsigned int /*clientID*/, unsigned int shipID)
{
    CClientGameobj* const found = ClientObjDB_FindObject(shipID, 1);
    if (found != nullptr && found->GetManagerKind() == ClientGameobjKind::SHIP)
    {
        CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(found);
        ship->AddShipFlags(SHIP_FLAG_TRADE_REQUEST);
        ChatGroupTradeRequestReceived(shipID);
    }
    ++g_PendingTradeRequestCount;
}

// The mirror of RequestTrade.
// Retail: 0x005a6200
void IClientImpl::SendCommonPlayerTradeStopTradeRequest(unsigned int /*clientID*/, unsigned int shipID)
{
    CClientGameobj* const found = ClientObjDB_FindObject(shipID, 1);
    if (found != nullptr && found->GetManagerKind() == ClientGameobjKind::SHIP)
    {
        CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(found);
        ship->ClearShipFlags(SHIP_FLAG_TRADE_REQUEST);
        ChatGroupTradeRequestRemoved(shipID);
    }
    g_TradeRequested = 0;
    --g_PendingTradeRequestCount;
}

// FLPACKET_SERVER_PLAYERLIST (add): the name, the player id, a byte flag.
// Retail: 0x005a6380
void IClientImpl::SendServerPlayerListAdd(unsigned int /*clientID*/, const wchar_t* name, unsigned int playerID,
                                          bool alreadyPresent)
{
    std::wstring const nameCopy(name, wcslen(name));
    // Map insert; an existing entry is kept.
    std::map<unsigned, std::wstring>::iterator const it =
        g_PlayerListNames.insert(std::make_pair((unsigned)playerID, std::wstring())).first;
    it->second = nameCopy;
    ChatPlayerJoined(name, playerID, (unsigned char)alreadyPresent == 0);
}

// FLPACKET_SERVER_PLAYERLIST (remove).
// Retail: 0x005a64f0
void IClientImpl::SendServerPlayerListRemove(unsigned int /*clientID*/, unsigned int playerID)
{
    // The original inserts here too, so an unknown id gets an empty entry, and never erases from
    // the map; it then copies the name into a local nothing reads. Nothing reads the map at all;
    // here the departing player's entry is erased.
    g_PlayerListNames.erase((unsigned)playerID);
    ChatPlayerLeft(playerID, true);
}

// ---------------------------------------------------------------------------------------------
// IChatClient
// ---------------------------------------------------------------------------------------------

// FLPACKET_COMMON_CHATMSG. targetID is not read.
// Retail: 0x005a6250
void IClientImpl::SendCommonChatMsg(ChatID /*targetID*/, ChatID senderID, unsigned long size,
                                    const void* data)
{
    ChatDispatchIncoming(senderID, data, (unsigned)size);
}
