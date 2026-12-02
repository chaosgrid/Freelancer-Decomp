// The client's IClientImpl slots outside IClientS.cpp: the calls the server makes into the
// client for the game-flow mirror, the player state, the login and the chat client.
//
// The slot groups are the GF mirror forwards (slots 21..45, 74), the player-state block (slots
// 17, 66, 67, 70..80, 101..108, 110, 111, and IChatClient slot 0), the login forwards (slots
// 11..14) and three shared stubs (slots 10, 15, 16).
//
// Retail: freelancer.exe, IClientImpl (00437510..00437b30, 005a5a60..005a64f0, 005a81f0..005a8240).

#include "freelancer_client.h"

#include "NeuroNet/Missions/best_path.h"                // objective map slots 71 / 72 / 73 (DAT_0067294c)
#include "Core/player_state.h"   // player-state setters (FUN_004c3e20 ..)
#include "NeuroNet/Chat/chat_init.h"                // ChatDispatchIncoming (FUN_0046a150), FUN_0046b500/0046b520
#include "Space/client_gameobj.h"           // CClientGameobj / CClientShipGameobj
#include "Space/client_objdb.h"             // ClientObjDB_FindObject (FUN_005416c0)
#include "common_cobject.h"           // CEqObj
#include "common_goods.h"             // EquipDescList, the mirror property classes
#include "common_iface.h"             // ScriptBehavior
#include "common_id.h"                // MakeId
#include "common_net.h"               // MarshalBuffer
#include "common_reputation.h"        // Reputation::Vibe
#include "server_pub.h"            // IServer (DAT_0067ecd0)
#include "common_misc.h"              // SinglePlayer
#include "dacom.h"
#include "Space/HUD/hud_target.h"               // g_TradeRequested (DAT_00674b00)
#include "Network/login_mgr.h"                // CLoginMgr g_LoginMgr (DAT_0067e7b8)
#include "GameFlow/location_controller.h"       // LocationController setters (FUN_0043a5a0 ..)
#include "Common/misc_util.h"                // FmtStrSprintf (FUN_0041c970)
#include "NeuroNet/Missions/nn_mission_vendor.h"        // CNNMissionVendor, g_MissionVendorNoMissionsReason
#include "NeuroNet/nn_modal.h"                 // NNMainButtonOnModalOpen (FUN_0045a460)
#include "NeuroNet/Missions/nn_story_star.h"            // StoryStarOnMissionMessage (FUN_004b9c60, slot 70)
#include "NeuroNet/Economy/nn_trade.h"                 // g_NNTrade (DAT_006724b4)
#include "Space/player_behavior.h"          // SetTarget/StatusWindowNotification (FUN_004c83a0/b0)
#include "Space/player_spawn.h"             // player ids (DAT_00673344 / DAT_00673378)
#include "rpc_iclient_args.h"         // ServerSetReputationInfo (slot 66)
#include "Network/server_connect.h"           // GetLocalServerInterface (DAT_0067ecd0)
#include "Interface/win_factory.h"              // WinFactoryCreate (FUN_0059db20)
#include "bit_cast.h"

#include <list>
#include <map>
#include <stdint.h>
#include <string>
#include <string.h>
#include <utility>

namespace
{
    // DAT_006724b0 -- touched only by slots 107 / 108: incremented per trade request announced,
    // decremented per withdrawal, even when the ship is not found. Nothing reads it otherwise.
    int g_PendingTradeRequestCount = 0;

    // DAT_0067e770 -- player id -> name (static initialiser LAB_005a6270). Only slots 110 / 111
    // touch it; nothing reads it.
    std::map<unsigned, std::wstring> g_PlayerListNames;

    IServer* LocalServer()
    {
        return GetLocalServerInterface();
    }
}

// Retail .text:005b0840 (the static initializer of .data:Client).
IClientImpl::IClientImpl()
    : Field_0x08(0)
{
}

// ---------------------------------------------------------------------------------------------
// Shared stubs
// ---------------------------------------------------------------------------------------------

// LAB_0052fba0 (shared stub).
bool IClientImpl::Startup(unsigned int /*maxPlayers*/, unsigned int /*Port*/)
{
    return true;
}

// FUN_00401e90 (shared no-op).
void IClientImpl::Shutdown()
{
}

// LAB_0051ca40 (shared stub).
int IClientImpl::Update()
{
    return 1;
}

// ---------------------------------------------------------------------------------------------
// Login forwards (.text:005a81f0..005a824f) on CLoginMgr DAT_0067e7b8
// ---------------------------------------------------------------------------------------------

// LAB_005a81f0: DAT_0067ecbf = 1, then tail-jumps to CLoginMgr::OnConnectResponse (FUN_005a9c10).
void IClientImpl::OnConnect(unsigned int clientID)
{
    g_ServerConnected = true;
    g_LoginMgr.OnConnectResponse(clientID);
}

// LAB_005a8210: tail-jumps to CLoginMgr::OnLoginResponse (FUN_005aa660); the second argument
// points at the response, whose first byte is the login status.
void IClientImpl::SendServerLoginResponse(unsigned int clientID, const unsigned char& status)
{
    g_LoginMgr.OnLoginResponse(clientID, &status);
}

// LAB_005a8220: FUN_005aa9c0 on the connect context (ch2 0x03 FLPACKET_SERVER_CHARACTERINFO).
void IClientImpl::SendServerCharacterInfo(unsigned int /*ClientId*/, const CharacterSet& characters)
{
    CharacterSelectReceiveCharacterInfo(characters);
}

// LAB_005a8240: CLoginMgr::OnCharacterSelectResponse (FUN_005ab380). The CLoginMgr chain
// (NotifyCharacterSelectComplete) still reads the record as dwords, hence the cast.
void IClientImpl::SendServerCharSelectVerified(unsigned int /*ClientId*/,
                                               const ServerCharSelectVerifiedInfo& info)
{
    g_LoginMgr.OnCharacterSelectResponse(reinterpret_cast<unsigned int const*>(&info));
}

// ---------------------------------------------------------------------------------------------
// Player state (.text:005a5a60..)
// ---------------------------------------------------------------------------------------------

// LAB_005a5a60.
void IClientImpl::DisconnectClient(unsigned int /*ClientId*/)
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
// GF mirror forwards (.text:00437510..00437b30). ECX = DAT_00668708 is the LocationController.
// ---------------------------------------------------------------------------------------------

// LAB_00437510 (RET 8): FUN_004c3e20(ShipArchId) -- ch2 0x23 SETSHIPARCH.
void IClientImpl::SendServerSetShipArch(unsigned int /*ClientId*/, unsigned int shipArchID)
{
    SetPlayerShipArchetypeIDRetail(shipArchID);
}

// LAB_00437520 (RET 8): FUN_004c4f80(HullStatus) -- ch2 0x49 SETHULLSTATUS.
void IClientImpl::SendServerSetHullStatus(unsigned int /*ClientId*/, float hullStatus)
{
    SetPlayerHealthScaleRetail(hullStatus);
}

// LAB_00437530 (RET 8): FUN_004c3f30 -- ch2 0x48 SETCOLLISIONGROUPS (Server.dll hands over
// &PlayerData::m_CollisionGroups).
void IClientImpl::SendServerSetCollisionGroups(unsigned int /*ClientId*/,
                                               const std::list<CollisionGroupDesc>& groups)
{
    SyncPlayerCollisionGroupListRetail(groups);
}

// FUN_00437540 (RET 8) -- ch2 0x24 SETEQUIPMENT: FUN_004c4070 on a temporary EquipDescList.
void IClientImpl::SendServerSetEquipment(unsigned int /*ClientId*/, const EquipDescVector& equipment)
{
    EquipDescList const received(equipment);
    SyncPlayerEquipDescListRetail(received);
}

// LAB_004375e0 (RET 0xc): FUN_004c4170(AddResult, &Item) -- ch2 0x2e SETADDITEM; the callee
// reads only the EquipDesc.
void IClientImpl::SendServerSetAddItem(unsigned int /*ClientId*/, int addResult, const EquipDesc& item)
{
    AddPlayerEquipRetail((unsigned char)addResult, &item);
}

// LAB_00437600 (RET 0x10): FUN_004c4320(RemoveResult, ItemId, Count) -- ch2 0x2f SETREMOVEITEM.
// The first argument is never read by the callee.
void IClientImpl::SendServerSetRemoveItem(unsigned int /*ClientId*/, int removeResult, unsigned short itemID,
                                          int count)
{
    RemovePlayerEquipRetail((unsigned char)removeResult, itemID, count);
}

// LAB_00437620 (RET 0xc): LocationController FUN_0043a5a0(BaseId, RoomId) -- ch2 0x0d
// SETSTARTROOM.
void IClientImpl::SendServerSetStartRoom(unsigned int /*ClientId*/, unsigned int baseID, unsigned int roomID)
{
    SetClientLocationBaseStartLocation(baseID, roomID);
}

// LAB_004376e0 (RET 0xc): calls the shared no-op 0x0053aaa0 (Ghidra mislabels it
// IDPMsgHandler::OnReceive), so ch2 0x15 GFDESTROYCHARACTER does nothing.
void IClientImpl::SendServerGFDestroyCharacter(unsigned int /*ClientId*/, unsigned int /*RoomId*/,
                                               unsigned int /*Key*/)
{
}

// FUN_00437640 (RET 0xc) -- ch2 0x26 GFUPDATECHAR: LocationController FUN_0043abf0.
void IClientImpl::SendServerGFUpdateChar(unsigned int /*ClientId*/, const unsigned char* data,
                                         unsigned int size)
{
    MarshalBuffer buffer;
    buffer.UseReadBuffer(data, (int)size);
    CharacterProperties properties;
    properties.Unmarshal(&buffer);
    UpsertClientLocationRoomCharacter(properties);
}

// LAB_00437700 (RET 8): LocationController FUN_0043ace0(RoomId) -- ch2 0x0f GFCOMPLETECHARLIST.
void IClientImpl::SendServerGFCompleteCharList(unsigned int /*ClientId*/, unsigned int roomID)
{
    SetClientLocationRoomCharactersComplete(roomID);
}

// FUN_00437720 (RET 0xc) -- ch2 0x1a GFSCRIPTBEHAVIOR: as GFUPDATECHAR with ScriptBehavior and
// FUN_0043ade0.
void IClientImpl::SendServerGFScriptBehavior(unsigned int /*ClientId*/, const unsigned char* data,
                                             unsigned int size)
{
    MarshalBuffer buffer;
    buffer.UseReadBuffer(data, (int)size);
    ScriptBehavior behavior;
    behavior.Unmarshal(&buffer);
    UpsertClientLocationRoomScriptBehavior(behavior);
}

// LAB_004377c0 (RET 0xc): LocationController FUN_0043ae70(RoomId, BehaviorId) -- ch2 0x17
// GFDESTROYSCRIPTBEHAVIOR.
void IClientImpl::SendServerGFDestroyScriptBehavior(unsigned int /*ClientId*/, unsigned int roomID,
                                                    unsigned int behaviorID)
{
    EraseClientLocationRoomScriptBehavior(roomID, behaviorID);
}

// LAB_004377e0 (RET 8): LocationController FUN_0043af80(RoomId) -- ch2 0x11
// GFCOMPLETESCRIPTBEHAVIORLIST.
void IClientImpl::SendServerGFCompleteScriptBehaviorList(unsigned int /*ClientId*/, unsigned int roomID)
{
    SetClientLocationRoomScriptBehaviorsComplete(roomID);
}

// FUN_00437800 (RET 0xc) -- ch2 0x1f GFUPDATEAMBIENTSCRIPT: as GFUPDATECHAR with
// AmbientScriptProperties and FUN_0043b080.
void IClientImpl::SendServerGFUpdateAmbientScript(unsigned int /*ClientId*/, const unsigned char* data,
                                                  unsigned int size)
{
    MarshalBuffer buffer;
    buffer.UseReadBuffer(data, (int)size);
    AmbientScriptProperties properties;
    properties.Unmarshal(&buffer);
    UpsertClientLocationRoomAmbientScript(properties);
}

// LAB_00437890 (RET 0xc): LocationController FUN_0043b110(RoomId, Key) -- ch2 0x19
// GFDESTROYAMBIENTSCRIPT.
void IClientImpl::SendServerGFDestroyAmbientScript(unsigned int /*ClientId*/, unsigned int roomID,
                                                   unsigned int key)
{
    EraseClientLocationRoomAmbientScript(roomID, key);
}

// LAB_004378b0 (RET 8): LocationController FUN_0043b220(RoomId) -- ch2 0x13
// GFCOMPLETEAMBIENTSCRIPTLIST.
void IClientImpl::SendServerGFCompleteAmbientScriptList(unsigned int /*ClientId*/, unsigned int roomID)
{
    SetClientLocationRoomAmbientScriptsComplete(roomID);
}

// LAB_004378d0 (RET 0xc): LocationController FUN_0043a9f0(BaseId, Key) -- ch2 0x16
// GFDESTROYMISSIONCOMPUTER: the base runtime's MissionVendorProperties erase.
void IClientImpl::SendServerGFDestroyMissionComputer(unsigned int /*ClientId*/, unsigned int baseID,
                                                     unsigned int key)
{
    EraseClientLocationBaseMissionOffer(baseID, key);
}

// FUN_004378f0 (RET 0xc) -- ch2 0x1d GFUPDATEMISSIONCOMPUTER: as GFUPDATECHAR with
// MissionVendorProperties and FUN_0043a960 (the base runtime's +0x00 bucket upsert).
void IClientImpl::SendServerGFUpdateMissionComputer(unsigned int /*ClientId*/, const unsigned char* data,
                                                    unsigned int size)
{
    MarshalBuffer buffer;
    buffer.UseReadBuffer(data, (int)size);
    MissionVendorProperties properties;
    properties.Unmarshal(&buffer);
    UpsertClientLocationBaseMissionOffer(properties);
}

// LAB_00437990 (RET 8): LocationController FUN_0043aaf0(BaseId) -- ch2 0x10
// GFCOMPLETEMISSIONCOMPUTERLIST, the base runtime's +0x14 byte.
void IClientImpl::SendServerGFCompleteMissionComputerList(unsigned int /*ClientId*/, unsigned int baseID)
{
    SetClientLocationBaseMissionListComplete(baseID);
}

// FUN_004379b0 (RET 0xc) -- ch2 0x20 GFMISSIONVENDORACCEPTANCE: FUN_0048d4a0 (cdecl).
void IClientImpl::SendServerGFMissionVendorAcceptance(unsigned int /*ClientId*/, const unsigned char* data,
                                                      unsigned int size)
{
    MarshalBuffer buffer;
    buffer.UseReadBuffer(data, (int)size);
    MissionVendorAcceptanceInfo acceptance;
    acceptance.Unmarshal(&buffer);
    CNNMissionVendor::OnAcceptResult(acceptance);
}

// LAB_00437a40 (RET 8): DAT_00672038 = Reason -- ch2 0x5a GFMISSIONVENDORWHYEMPTY.
void IClientImpl::SendServerGFMissionVendorWhyEmpty(unsigned int /*ClientId*/, unsigned int reason)
{
    g_MissionVendorNoMissionsReason = (int)reason;
}

// LAB_00437a50 (RET 0xc): LocationController FUN_0043a750(BaseId, Key) -- ch2 0x14
// GFDESTROYNEWSBROADCAST: the base runtime's NewsBroadcastProperties erase.
void IClientImpl::SendServerGFDestroyNewsBroadcast(unsigned int /*ClientId*/, unsigned int baseID,
                                                   unsigned int key)
{
    EraseClientLocationBaseNews(baseID, key);
}

// FUN_00437a70 (RET 0xc) -- ch2 0x1e GFUPDATENEWSBROADCAST: as GFUPDATECHAR with
// NewsBroadcastProperties and FUN_0043a6c0 (the base runtime's +0x18 bucket upsert).
void IClientImpl::SendServerGFUpdateNewsBroadcast(unsigned int /*ClientId*/, const unsigned char* data,
                                                  unsigned int size)
{
    MarshalBuffer buffer;
    buffer.UseReadBuffer(data, (int)size);
    NewsBroadcastProperties properties;
    properties.Unmarshal(&buffer);
    UpsertClientLocationBaseNews(properties);
}

// LAB_00437b10 (RET 8): LocationController FUN_0043a860(BaseId) -- ch2 0x0e
// GFCOMPLETENEWSBROADCASTLIST, the base runtime's +0x2c byte.
void IClientImpl::SendServerGFCompleteNewsBroadcastList(unsigned int /*ClientId*/, unsigned int baseID)
{
    SetClientLocationBaseNewsListComplete(baseID);
}

// LAB_00437b30: tail call into the server interface's slot 59 (MissionSaveB, vt+0xec).
void IClientImpl::SendServerMissionSaveA(unsigned int clientID, unsigned long missionID)
{
    LocalServer()->MissionSaveB(clientID, missionID);
}

// ---------------------------------------------------------------------------------------------
// Reputation / mission / stats (.text:005a5a90..005a5fb0)
// ---------------------------------------------------------------------------------------------

// LAB_005a5ac0 (RET 8) -- ch2 0x29 SETREPUTATION.
void IClientImpl::SendServerSetReputation(unsigned int /*ClientId*/, const ServerSetReputationInfo& info)
{
    if (!SinglePlayer())
    {
        Reputation::Vibe::EnsureExists(info.vibeHandle);
        Reputation::Vibe::SetAttitudeTowardsPlayer(info.vibeHandle, info.attitude);
        Reputation::Vibe::SetAffiliation(info.vibeHandle, info.affiliation, false);
        return;
    }
    wchar_t const* displayName = info.displayName;
    wchar_t printed[0x18];
    if (info.nameB.m_MadLibID != 0)
    {
        FmtStrSprintf(&info.nameB, printed, 0x18);
        displayName = printed;
    }
    // Retail quirk: Vibe::GetRank writes into the stack slot that held the Info pointer, so the
    // rank's initial value (kept when GetRank leaves it alone) is the pointer's own bits.
    unsigned rank = (unsigned)reinterpret_cast<uintptr_t>(&info);
    Reputation::Vibe::GetRank(info.vibeHandle, rank);
    Reputation::Vibe::Set(info.vibeHandle, info.affiliation, rank, info.relationCount,
                          info.relations, info.nameA, info.nameB, displayName);
}

// LAB_005a5a90 (RET 8) -- ch2 0x2a ADJUSTATTITUDE. The group goes by reference to the record's
// own +0x00, hence the int view of that unsigned field.
void IClientImpl::SendServerAdjustAttitude(unsigned int /*ClientId*/, const PayloadServerAdjustAttitude& info)
{
    int const playerVibe = GetPlayerRepVibeRetail(); // FUN_004c4670 -> DAT_0061226c
    Reputation::Vibe::AdjustAttitude(*reinterpret_cast<int const*>(&info.vibeHandle), playerVibe,
                                     info.attitude);
}

// LAB_005a5ba0 (RET 8) -- ch2 0x45 SET_MISSION_MESSAGE: FUN_004b9c60.
void IClientImpl::SendServerSetMissionMessage(const unsigned int& /*ClientId*/, const SetMissionMessageInfo& message)
{
    StoryStarOnMissionMessage(&message.text, (int)message.type);
}

// FUN_005a5b60 (RET 8) -- ch2 0x34 REPLACEMISSIONOBJECTIVE, body in best_path.cpp.
void IClientImpl::SendServerReplaceMissionObjective(const unsigned int& /*ClientId*/,
                                                    const ServerReplaceMissionObjectiveInfo& info)
{
    BestPathReplaceObjective(&info);
}

// LAB_005a5bc0 (RET 8) -- ch2 0x35 SETMISSIONOBJECTIVES, body in best_path.cpp.
void IClientImpl::SendServerSetMissionObjectives(const unsigned int& /*ClientId*/,
                                                 const ServerSetMissionObjectivesInfo& info)
{
    BestPathSetObjectives(&info);
}

// LAB_005a5e80 (RET 8) -- ch2 0x33 SETMISSIONOBJECTIVESTATE, body in best_path.cpp.
void IClientImpl::SendServerSetMissionObjectiveState(const unsigned int& /*ClientId*/,
                                                     const ServerMissionObjectiveStateInfo& info)
{
    BestPathSetObjectiveState(&info);
}

// FUN_005a5ed0 (RET 0xc) -- ch2 0x46 MARKOBJ: the object in bucket 1, else 2, else 7
// (FUN_005416c0); when found, FUN_00547550(DAT_00673344, MarkType) on it -- the watch-list flag.
void IClientImpl::SendServerMarkObj(const unsigned int& /*ClientId*/, unsigned int objectID, int markType)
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

// LAB_005a5f20 (RET 8) -- ch2 0x47 CFGINTERFACENOTIFICATION: "target_window" sets
// .data:00673568 (FUN_004c83a0), "status_window" .data:0067356c (FUN_004c83b0). Param is read
// as float bits; the record's +0x08 is unread.
void IClientImpl::SendServerCfgInterfaceNotification(const unsigned int& /*ClientId*/,
                                                     const PayloadServerCfgInterfaceNotification& info)
{
    unsigned int const targetWindow = MakeID("target_window");
    unsigned int const statusWindow = MakeID("status_window");
    if (info.notifType == targetWindow)
    {
        SetTargetWindowNotification(BitCast<float>(info.param));
        return;
    }
    if (info.notifType == statusWindow)
    {
        SetStatusWindowNotification(BitCast<float>(info.param));
    }
}

// LAB_005a5f70 (RET 8): FUN_004c4cf0(Cash, 0) -- ch2 0x30 SETCASH.
void IClientImpl::SendServerSetCash(const unsigned int& /*ClientId*/, int cash)
{
    SetPlayerCreditsRetail((unsigned)cash, 0);
}

// LAB_005a5f90 (RET 8): FUN_004c4d70(NumKills) -- ch2 0x3e SETNUMKILLS.
void IClientImpl::SendServerSetNumKills(const unsigned int& /*ClientId*/, int numKills)
{
    SetPlayerNumKillsRetail((unsigned)numKills);
}

// LAB_005a5fa0 (RET 8): FUN_004c4d80(NumSuccesses) -- ch2 0x3f SETMISSIONSUCCESSES.
void IClientImpl::SendServerSetMissionSuccesses(const unsigned int& /*ClientId*/, int numSuccesses)
{
    SetPlayerMissionSuccessesRetail((unsigned)numSuccesses);
}

// LAB_005a5fb0 (RET 8): FUN_004c4d90(NumFailures) -- ch2 0x40 SETMISSIONFAILURES.
void IClientImpl::SendServerSetMissionFailures(const unsigned int& /*ClientId*/, int numFailures)
{
    SetPlayerMissionFailuresRetail((unsigned)numFailures);
}

// ---------------------------------------------------------------------------------------------
// Player trade (.text:005a5fc0..005a61b3), FLPACKET_COMMON_PLAYER_TRADE on NN_Trade
// ---------------------------------------------------------------------------------------------

// LAB_005a5fc0 (RET 8): the factory result is not kept -- the NN_Trade ctor stores
// DAT_006724b4 -- and retail does not test the window pointer.
void IClientImpl::SendCommonPlayerTradeInitiateTrade(unsigned int /*ClientId*/, unsigned int shipID)
{
    NNMainButtonOnModalOpen(); // FUN_0045a460
    WinFactoryCreate("NN_Trade", "NN_Trade", nullptr, nullptr);
    Vector const where = {0.0f, 0.35f, -1.4f};
    g_NNTrade->SetPosition(&where);
    g_NNTrade->m_Flags = (unsigned char)(g_NNTrade->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    g_NNTrade->SetTarget(shipID); // FUN_004c2510
    ChatGroupTradeRequestRemoved(shipID); // FUN_0046b520
}

// LAB_005a6070 (RET 8). A completed trade (Reason == 1) re-syncs the ship's cargo with the
// player's equipment list; retail tests neither narrowed pointer (m_ManagerKind 1, class 0x503)
// for null.
void IClientImpl::SendCommonPlayerTradeTerminateTrade(unsigned int /*ClientId*/, int reason)
{
    if (g_NNTrade != nullptr)
    {
        if (reason == 1)
        {
            CClientGameobj* const found = ClientObjDB_FindObject(GetPlayerCharacterID(), 1);
            if (found != nullptr)
            {
                CClientGameobj* const ship = (found->m_ManagerKind == ClientGameobjKind::SHIP) ? found : nullptr;
                CObject* const obj = ship->GetObject();
                CEqObj* const eq = ObjectCast<CEqObj>(obj, CObject::CLASS_SHIP);
                eq->SyncCargo(GetPlayerEquipDescListRetail());
            }
        }
        g_NNTrade->SetProperty(WIN_MSG_HIDE, 0, 0);
    }
    g_TradeRequested = 0; // DAT_00674b00
}

// LAB_005a6040 (RET 0xc).
void IClientImpl::SendCommonPlayerTradeAcceptTrade(unsigned int /*ClientId*/, unsigned int shipID, bool accepted)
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

// LAB_005a6100 (RET 0xc): either way both "accepted" texts drop back to red.
void IClientImpl::SendCommonPlayerTradeSetTradeMoney(unsigned int /*ClientId*/, unsigned int shipID,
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

// LAB_005a6140 (RET 0xc): as SetTradeMoney with FUN_004c2220 (the other player offered the item).
void IClientImpl::SendCommonPlayerTradeAddTradeEquip(unsigned int /*ClientId*/, unsigned int shipID,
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

// LAB_005a6180 (RET 0xc): as SetTradeMoney with FUN_004c2380 (the other player took the item
// back).
void IClientImpl::SendCommonPlayerTradeDelTradeEquip(unsigned int /*ClientId*/, unsigned int shipID,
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

// FUN_005a61c0 (RET 8): m_ShipFlags bit 2 (+0x18c) marks a ship with a pending trade request,
// queued on NN_GroupControl (AddTradeRequest FUN_004632f0).
void IClientImpl::SendCommonPlayerTradeRequestTrade(unsigned int /*ClientId*/, unsigned int shipID)
{
    CClientGameobj* const found = ClientObjDB_FindObject(shipID, 1);
    if (found != nullptr && found->m_ManagerKind == ClientGameobjKind::SHIP)
    {
        CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(found);
        ship->m_ShipFlags = (unsigned char)(ship->m_ShipFlags | SHIP_FLAG_TRADE_REQUEST);
        ChatGroupTradeRequestReceived(shipID); // FUN_0046b500
    }
    ++g_PendingTradeRequestCount;
}

// FUN_005a6200 (RET 8): the mirror of RequestTrade.
void IClientImpl::SendCommonPlayerTradeStopTradeRequest(unsigned int /*ClientId*/, unsigned int shipID)
{
    CClientGameobj* const found = ClientObjDB_FindObject(shipID, 1);
    if (found != nullptr && found->m_ManagerKind == ClientGameobjKind::SHIP)
    {
        CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(found);
        ship->m_ShipFlags = (unsigned char)(ship->m_ShipFlags & ~SHIP_FLAG_TRADE_REQUEST);
        ChatGroupTradeRequestRemoved(shipID); // FUN_0046b520
    }
    g_TradeRequested = 0; // DAT_00674b00
    --g_PendingTradeRequestCount;
}

// FUN_005a6380 (RET 0x10) -- ch2 0x52 PLAYERLIST (add): the name, the player id, a byte flag.
void IClientImpl::SendServerPlayerListAdd(unsigned int /*ClientId*/, const wchar_t* name, unsigned int playerID,
                                          bool alreadyPresent)
{
    std::wstring const nameCopy(name, wcslen(name));
    // FUN_005a70b0: map insert, an existing entry kept.
    std::map<unsigned, std::wstring>::iterator const it =
        g_PlayerListNames.insert(std::make_pair((unsigned)playerID, std::wstring())).first;
    it->second = nameCopy;
    ChatPlayerJoined(name, playerID, (unsigned char)alreadyPresent == 0);
}

// FUN_005a64f0 (RET 8) -- ch2 0x52 PLAYERLIST (remove).
void IClientImpl::SendServerPlayerListRemove(unsigned int /*ClientId*/, unsigned int playerID)
{
    // Retail inserts here too (005a654f, FUN_005a70b0), so an unknown id gets an empty entry, and
    // nothing ever erases from DAT_0067e770; it then copies the name into a local nothing reads.
    // Nothing reads the map at all; the port erases the departing player's entry.
    g_PlayerListNames.erase((unsigned)playerID);
    ChatPlayerLeft(playerID, true);
}

// ---------------------------------------------------------------------------------------------
// IChatClient
// ---------------------------------------------------------------------------------------------

// IChatClient slot 0, LAB_005a6250 (RET 0x10) -- ch1 CHATMSG: FUN_0046a150. TargetId is not
// read.
void IClientImpl::SendCommonChatMsg(ChatID /*TargetId*/, ChatID senderID, unsigned long size,
                                    const void* data)
{
    ChatDispatchIncoming(senderID, data, (unsigned)size);
}
