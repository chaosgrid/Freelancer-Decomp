// IServer (the server interface), IChatServer, Server.dll's two C factories and its three
// chat-hook data exports.
//
// Separate from Pub.h (which includes it) so that FLServer.exe's MFC code, whose CObject
// clashes with Freelancer's, can name IServer without seeing Object.h. Closure:
// IServerTypes.h and Exports.h.
//
// Retail: Server.dll, interface IServer.

#pragma once

#include "Exports.h"
#include "IServerTypes.h"
#include <list>

// The server interface. Each IServerImpl (src/include/Server/IServerImpl.h,
// src/include/RPC/IServerImpl.h) adds PushToServer as its own virtual after these methods;
// GetServerStats is a non-virtual IServerImpl member.
//
// Most methods take the payload first and the session id last. InterfaceItemUsed, RTCDone,
// AbortMission, PopUpDialog, InitiateTrade, RequestTrade, StopTradelane, MissionSaveB and
// SetWeaponGroup take the session id first. rpclocal never serializes the session id, which
// is implicit in single player.
struct IServer {
    virtual void FireWeapon(unsigned int playerID, const FireWeaponInfo& info) = 0;

    virtual void ActivateEquip(unsigned int playerID, const ActivateEquipInfo& info) = 0;

    virtual void ActivateCruise(unsigned int playerID, const ActivateCruiseInfo& info) = 0;

    virtual void ActivateThrusters(unsigned int playerID, const ActivateThrustersInfo& info) = 0;

    virtual void SetTarget(unsigned int playerID, const SetTargetInfo& info) = 0;

    virtual void TractorObjects(unsigned int playerID, const TractorObjectsInfo& info) = 0;

    virtual void GoTradelane(unsigned int playerID, const GoTradelaneInfo& info) = 0;

    // rpclocal serializes the last three only, so the session id is the first argument. The
    // client sends {its ship, entrance ring, exit ring}; Server.dll hands them to
    // CStarSystem::NotifyStopTradelane in that order.
    virtual void StopTradelane(unsigned int sessionID, unsigned int shipID, unsigned int tradelaneRing1, unsigned int tradelaneRing2) = 0;

    virtual void JettisonCargo(unsigned int playerID, const JettisonCargoInfo& info) = 0;

    virtual bool Startup(const StartupInfo& info) = 0;

    virtual void Shutdown() = 0;

    virtual int Update() = 0;

    virtual void ElapseTime(float dt) = 0;

    // Does nothing in both modules.
    virtual void SetActiveConnection(FLConnection conn) = 0;

    // rpclocal's body returns true.
    virtual bool SwapConnections(FLConnection connA, FLConnection connB) = 0;

    // password: the wide-string session password, null when none.
    virtual void Connect(const char* serverName, unsigned short* password) = 0;

    virtual void DisConnect(unsigned int sessionID, FLConnection type) = 0;

    virtual void OnConnect(unsigned int sessionID) = 0;

    virtual void Login(const LoginInfo& info, unsigned int sessionID) = 0;

    virtual void CharacterInfoReq(unsigned int sessionID, bool sendEmpty) = 0;

    virtual void CharacterSelect(const CharacterID& charID, unsigned int sessionID) = 0;

    virtual void NewCharacterInfoReq(unsigned int sessionID) = 0;

    virtual void CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID) = 0;

    virtual void DestroyCharacter(const CharacterID& charID, unsigned int sessionID) = 0;

    virtual void CharacterSkipAutosave(unsigned int sessionID) = 0;

    virtual void ReqShipArch(unsigned int archID, unsigned int sessionID) = 0;

    virtual void ReqHullStatus(float hullStatus, unsigned int sessionID) = 0;

    virtual void ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, unsigned int sessionID) = 0;

    virtual void ReqEquipment(const EquipDescList& equipment, unsigned int sessionID) = 0;

    virtual void ReqCargo(const EquipDescList& cargo, unsigned int sessionID) = 0;

    virtual void ReqAddItem(unsigned int archID, const char* hardpoint, int count, float health, unsigned char mounted, unsigned int sessionID) = 0;

    virtual void ReqRemoveItem(unsigned short equipID, int count, unsigned int sessionID) = 0;

    virtual void ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health, unsigned char mounted, unsigned int sessionID) = 0;

    virtual void ReqSetCash(int cash, unsigned int sessionID) = 0;

    virtual void ReqChangeCash(int delta, unsigned int sessionID) = 0;

    virtual void BaseEnter(unsigned int baseID, unsigned int sessionID) = 0;

    virtual void BaseExit(unsigned int baseID, unsigned int sessionID) = 0;

    virtual void LocationEnter(unsigned int locationID, unsigned int sessionID) = 0;

    virtual void LocationExit(unsigned int locationID, unsigned int sessionID) = 0;

    virtual void BaseInfoRequest(unsigned int baseID, unsigned int sessionID, bool full) = 0;

    virtual void LocationInfoRequest(unsigned int locationID, unsigned int sessionID, bool full) = 0;

    virtual void GFObjSelect(unsigned int objectID, unsigned int sessionID) = 0;

    virtual void GFGoodVaporized(const GFGoodVaporizedInfo& info, unsigned int sessionID) = 0;

    // The answer to a mission offer: offerKind (MissionOfferKind) says what offerID identifies.
    virtual void MissionResponse(unsigned int offerID, unsigned long offerKind, unsigned char accepted, unsigned int sessionID) = 0;

    virtual void TradeResponse(const unsigned char* data, int size, unsigned int sessionID) = 0;

    virtual void GFGoodBuy(const GFGoodBuyInfo& info, unsigned int sessionID) = 0;

    virtual void GFGoodSell(const GFGoodSellInfo& info, unsigned int sessionID) = 0;

    // shipObjectID is the player's ship: Server.dll looks it up and requires its
    // CSimple::m_OwnerPlayer to be sessionID; the gate is read from the ship.
    virtual void SystemSwitchOutComplete(unsigned int shipObjectID, unsigned int sessionID) = 0;

    virtual void PlayerLaunch(unsigned int shipID, unsigned int sessionID) = 0;

    // Both arguments are serialized, so neither is the implicit session id: Server.dll
    // resolves the object from objectID and passes baseObjID to its
    // IObjAffect::LaunchComplete.
    virtual void LaunchComplete(unsigned int baseObjID, unsigned int objectID) = 0;

    // Same shape as LaunchComplete: systemID goes to IObjAffect::JumpInComplete.
    virtual void JumpInComplete(unsigned int systemID, unsigned int objectID) = 0;

    // All three arguments are serialized; Server.dll resolves the object from shipID. The client passes the player's ship, the
    // hailed object and the player's system.
    virtual void Hail(unsigned int shipID, unsigned int targetID, unsigned int systemID) = 0;

    virtual void SPObjUpdate(const SPObjUpdateInfo& info, unsigned int sessionID) = 0;

    virtual void SPMunitionCollision(const SPMunitionCollisionInfo& info, unsigned int sessionID) = 0;

    virtual void SPBadLandsObjCollision(const SPBadLandsObjCollisionInfo& info, unsigned int sessionID) = 0;

    virtual void SPObjCollision(const SPObjCollisionInfo& info, unsigned int sessionID) = 0;

    virtual void SPRequestUseItem(const SPUseItem& info, unsigned int sessionID) = 0;

    virtual void SPRequestInvincibility(unsigned int shipID, unsigned char invincible, InvincibilityReason reason, unsigned int sessionID) = 0;

    virtual void SaveGame(const CharacterID& charID, const wchar_t* description, unsigned int sessionID) = 0;

    // rpclocal serializes only missionID, so the session id is the first argument.
    virtual void MissionSaveB(unsigned int sessionID, unsigned long missionID) = 0;

    // Server.dll resolves objectID and calls its
    // IObjAffect::RequestEvent(eventType, &targetID, &secondID, flag, nullptr).
    virtual void RequestEvent(int eventType, unsigned int objectID, unsigned int targetID, unsigned int secondID, unsigned long flag, unsigned int sessionID) = 0;

    // IObjAffect::RequestCancel(eventType, &targetID, arg3) on objectID.
    virtual void RequestCancel(int eventType, unsigned int objectID, unsigned int targetID, unsigned long arg3, unsigned int sessionID) = 0;

    virtual void MineAsteroid(unsigned int systemID, const Vector& position, unsigned int lootID, unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID) = 0;

    virtual void CommComplete(unsigned int speakerID, unsigned int listenerID, unsigned int lastTextID,
                              CommResult result) = 0;

    virtual void RequestCreateShip(unsigned int sessionID) = 0;

    virtual void SPScanCargo(const unsigned int& scannerID, const unsigned int& targetID, unsigned int sessionID) = 0;

    virtual void SetManeuver(unsigned int sessionID, const SetManeuverInfo& info) = 0;

    virtual void InterfaceItemUsed(unsigned int sessionID, unsigned int itemID) = 0;

    virtual void AbortMission(unsigned int sessionID, unsigned int missionID) = 0;

    virtual void RTCDone(unsigned int sessionID, unsigned int rtcID) = 0;

    virtual void SetWeaponGroup(unsigned int sessionID, unsigned char* data, int size) = 0;

    virtual void SetVisitedState(unsigned int sessionID, unsigned char* data, int size) = 0;

    virtual void RequestBestPath(unsigned int sessionID, unsigned char* data, int size) = 0;

    virtual void RequestPlayerStats(unsigned int sessionID, unsigned char* data, int size) = 0;

    // buttons = the button the player answered a mission pop-up with: 1 yes, 2 no, 4 later,
    // 8 close/ok (freelancer.exe's CNNMissionMessage, and 4 when another panel takes the
    // pop-up down) -- the same bits Content's Cnd_PopUpDialog tests (YES 1 / NO 2 / LATER 4 /
    // CLOSE 8).
    virtual void PopUpDialog(unsigned int sessionID, unsigned int buttons) = 0;

    virtual void RequestGroupPositions(unsigned int sessionID, unsigned char* data, int size) = 0;

    virtual void SetMissionLog(unsigned int sessionID, unsigned char* data, int size) = 0;

    virtual void SetInterfaceState(unsigned int sessionID, unsigned char* data, int size) = 0;

    virtual void RequestRankLevel(unsigned int sessionID, unsigned char* data, int size) = 0;

    virtual void InitiateTrade(unsigned int sessionID, unsigned int targetSessionID) = 0;

    virtual void TerminateTrade(unsigned int sessionID, int reason) = 0;

    virtual void AcceptTrade(unsigned int sessionID, bool accepted) = 0;

    virtual void SetTradeMoney(unsigned int sessionID, unsigned long money) = 0;

    virtual void AddTradeEquip(unsigned int sessionID, const EquipDesc& equip) = 0;

    virtual void DelTradeEquip(unsigned int sessionID, const EquipDesc& equip) = 0;

    virtual void RequestTrade(unsigned int sessionID, unsigned int targetSessionID) = 0;

    virtual void StopTradeRequest(unsigned int sessionID) = 0;

    virtual void ReqDifficultyScale(float scale, unsigned int sessionID) = 0;

    virtual unsigned int GetServerID() = 0;

    virtual const char* GetServerSig() = 0;

    // Takes the stats dump name.
    virtual void DumpPacketStats(const char* name) = 0;

    // rpclocal serializes only baseID; the second argument is the session id.
    virtual void Dock(const unsigned int& baseID, const unsigned int& sessionID) = 0;
};

// The chat interface; IServerImpl derives from both IServer and IChatServer.
class IChatServer {
public:
    // size is the byte size of data, a BinaryRDL buffer (SubmitChat hands both to
    // CBinaryRDLReader::ExtractTextFromBuffer). systemID is -1 when the caller has none
    // (rpclocal's CHATMSG).
    virtual void SubmitChat(ChatID sender, unsigned long size, const void* data, ChatID target, int systemID) = 0;
};

// Server.dll data exports, zero-initialised, that nothing inside Server.dll ever writes: a
// host installs them. IServerImpl::SubmitChat calls them with the decoded chat text and a
// player or system id -- see src/Game/Server/FLChatServer.cpp. FLServer.exe's chat dialogs
// install them. The original's text type is VC6's `unsigned short*`; here it is wchar_t.
// retail: g_pPrivateChatHook
extern SERVER_API void (__cdecl* g_PrivateChatHook)(wchar_t* text, int playerID);
// retail: g_pSystemChatHook
extern SERVER_API void (__cdecl* g_SystemChatHook)(wchar_t* text, int systemID);
// retail: g_pUniverseChatHook
extern SERVER_API void (__cdecl* g_UniverseChatHook)(wchar_t* text, int playerID);

// Export functions (C API)
extern "C" {
    SERVER_API IServer* __cdecl GetServerInterface();
    SERVER_API void* __cdecl GetChatServerInterface();
}
