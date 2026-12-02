// IServerImpl: Server.dll's implementation of IServer and IChatServer, and its exported instance
// `Server`.
//
// Retail exports the whole class and the object itself as the undecorated data export `Server`.
// FLServer.exe calls the members directly with ECX = &Server (Startup, Shutdown, Update, ...) or
// &Server + 4, the IChatServer subobject (SubmitChat). rpclocal.dll exports a different struct of
// the same name (rpc_iserver.h); the two never meet in one translation unit.
//
// Retail: Server.dll, class IServerImpl.

// Retail Server.dll exports the whole class (`??0IServerImpl@@`, `??4`, the two `??_7`
// vftables, every IServer override, PushToServer, SubmitChat, the non-virtual GetServerStats)
// and the object itself as the undecorated data export `Server`. FLServer.exe calls the
// members directly through its import table with ECX = &Server (Startup / Shutdown / Update /
// ElapseTime / GetServerStats / GetServerID / GetServerSig) or ECX = &Server + 4, the
// IChatServer subobject (SubmitChat from the chat dialogs).
//
// rpclocal.dll exports a DIFFERENT struct of the same name and layout prefix
// (src/include/rpc_iserver.h). The two never meet in one translation unit: this header is for
// Server.dll and its direct importers (FLServer.exe / RemoteClient.dll), rpc_iserver.h
// for the rpclocal / RemoteServer proxies.
// That is also why server_pub.h does not include this header.
//
// Closure: server_iserver.h (IServer, IChatServer, SERVER_API) and server_types.h
// (ServerStats, the parameter structs). It must never reach server_pub.h /
// common_cobject.h, so MFC translation units can include it.
#pragma once

#include "server_iserver.h"
#include "server_types.h"
#include <list>

// RemoteClient emits the inline members and tables; their virtual bodies still
// come from Server.dll. Data and factory exports keep the separate SERVER_API.
#if defined(SERVER_EXPORTS) || defined(REMOTECLIENT_EXPORTS)
#define SERVER_ISERVERIMPL_API __declspec(dllexport)
#else
#define SERVER_ISERVERIMPL_API __declspec(dllimport)
#endif

// C4275: IServer / IChatServer are not exported themselves -- as in retail, which exports no
// IServer / IChatServer symbol.
#pragma warning(push)
#pragma warning(disable : 4275)

// ===========================================================================
// IServerImpl -- retail .data:Server (06d8facc), TWELVE bytes: IServer vptr at +0x00
// (??_7IServerImpl@@6BIServer@@@, .rdata:06d65bcc, 93 entries -- IServer's 92 plus
// PushToServer), IChatServer vptr at +0x04 (??_7IServerImpl@@6BIChatServer@@@, one entry,
// SubmitChat), one dword at +0x08. Bodies: src/Server/server_iserverimpl.cpp, server_iservers.cpp
// and server_chat.cpp (SubmitChat).
// ===========================================================================
struct SERVER_ISERVERIMPL_API IServerImpl : public IServer, public IChatServer {
public:
    // --- IServer, slot order (server_iserver.h) ---
    void FireWeapon(unsigned int playerID, const FireWeaponInfo& info) override;
    void ActivateEquip(unsigned int playerID, const ActivateEquipInfo& info) override;
    void ActivateCruise(unsigned int playerID, const ActivateCruiseInfo& info) override;
    void ActivateThrusters(unsigned int playerID, const ActivateThrustersInfo& info) override;
    void SetTarget(unsigned int playerID, const SetTargetInfo& info) override;
    void TractorObjects(unsigned int playerID, const TractorObjectsInfo& info) override;
    void GoTradelane(unsigned int playerID, const GoTradelaneInfo& info) override;
    void StopTradelane(unsigned int sessionID, unsigned int shipID, unsigned int tradelaneRing1, unsigned int tradelaneRing2) override;
    void JettisonCargo(unsigned int playerID, const JettisonCargoInfo& info) override;
    bool Startup(const StartupInfo& info) override;
    void Shutdown() override;
    int Update() override;
    void ElapseTime(float dt) override;
    void SetActiveConnection(FLConnection conn) override;
    bool SwapConnections(FLConnection connA, FLConnection connB) override;
    void Connect(const char* serverName, unsigned short* password) override;
    void DisConnect(unsigned int sessionID, FLConnection type) override;
    void OnConnect(unsigned int sessionID) override;
    void Login(const LoginInfo& info, unsigned int sessionID) override;
    void CharacterInfoReq(unsigned int sessionID, bool sendEmpty) override;
    void CharacterSelect(const CharacterID& charID, unsigned int sessionID) override;
    void NewCharacterInfoReq(unsigned int sessionID) override;
    void CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID) override;
    void DestroyCharacter(const CharacterID& charID, unsigned int sessionID) override;
    void CharacterSkipAutosave(unsigned int sessionID) override;
    void ReqShipArch(unsigned int archID, unsigned int sessionID) override;
    void ReqHullStatus(float hullStatus, unsigned int sessionID) override;
    void ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, unsigned int sessionID) override;
    void ReqEquipment(const EquipDescList& equipment, unsigned int sessionID) override;
    void ReqCargo(const EquipDescList& cargo, unsigned int sessionID) override;
    void ReqAddItem(unsigned int archID, const char* hardpoint, int count, float health, unsigned char mounted, unsigned int sessionID) override;
    void ReqRemoveItem(unsigned short equipID, int count, unsigned int sessionID) override;
    void ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health, unsigned char mounted, unsigned int sessionID) override;
    void ReqSetCash(int cash, unsigned int sessionID) override;
    void ReqChangeCash(int delta, unsigned int sessionID) override;
    void BaseEnter(unsigned int baseID, unsigned int sessionID) override;
    void BaseExit(unsigned int baseID, unsigned int sessionID) override;
    void LocationEnter(unsigned int locationID, unsigned int sessionID) override;
    void LocationExit(unsigned int locationID, unsigned int sessionID) override;
    void BaseInfoRequest(unsigned int baseID, unsigned int sessionID, bool full) override;
    void LocationInfoRequest(unsigned int locationID, unsigned int sessionID, bool full) override;
    void GFObjSelect(unsigned int objectID, unsigned int sessionID) override;
    void GFGoodVaporized(const GFGoodVaporizedInfo& info, unsigned int sessionID) override;
    void MissionResponse(unsigned int offerID, unsigned long offerKind, unsigned char accepted, unsigned int sessionID) override;
    void TradeResponse(const unsigned char* data, int size, unsigned int sessionID) override;
    void GFGoodBuy(const GFGoodBuyInfo& info, unsigned int sessionID) override;
    void GFGoodSell(const GFGoodSellInfo& info, unsigned int sessionID) override;
    void SystemSwitchOutComplete(unsigned int shipObjectID, unsigned int sessionID) override;
    void PlayerLaunch(unsigned int shipID, unsigned int sessionID) override;
    void LaunchComplete(unsigned int baseObjID, unsigned int objectID) override;
    void JumpInComplete(unsigned int systemID, unsigned int objectID) override;
    void Hail(unsigned int objectID, unsigned int arg1, unsigned int arg2) override;
    void SPObjUpdate(const SPObjUpdateInfo& info, unsigned int sessionID) override;
    void SPMunitionCollision(const SPMunitionCollisionInfo& info, unsigned int sessionID) override;
    void SPBadLandsObjCollision(const SPBadLandsObjCollisionInfo& info, unsigned int sessionID) override;
    void SPObjCollision(const SPObjCollisionInfo& info, unsigned int sessionID) override;
    void SPRequestUseItem(const SPUseItem& info, unsigned int sessionID) override;
    void SPRequestInvincibility(unsigned int shipID, unsigned char invincible, InvincibilityReason reason, unsigned int sessionID) override;
    void SaveGame(const CharacterID& charID, const wchar_t* description, unsigned int sessionID) override;
    void MissionSaveB(unsigned int sessionID, unsigned long missionID) override;
    void RequestEvent(int eventType, unsigned int objectID, unsigned int targetID, unsigned int secondID, unsigned long flag, unsigned int sessionID) override;
    void RequestCancel(int eventType, unsigned int objectID, unsigned int targetID, unsigned long arg3, unsigned int sessionID) override;
    void MineAsteroid(unsigned int systemID, const Vector& position, unsigned int lootID, unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID) override;
    void CommComplete(unsigned int arg0, unsigned int arg1, unsigned int arg2, CommResult result) override;
    void RequestCreateShip(unsigned int sessionID) override;
    void SPScanCargo(const unsigned int& scannerID, const unsigned int& targetID, unsigned int sessionID) override;
    void SetManeuver(unsigned int sessionID, const SetManeuverInfo& info) override;
    void InterfaceItemUsed(unsigned int sessionID, unsigned int itemID) override;
    void AbortMission(unsigned int sessionID, unsigned int missionID) override;
    void RTCDone(unsigned int sessionID, unsigned int rtcID) override;
    void SetWeaponGroup(unsigned int sessionID, unsigned char* data, int size) override;
    void SetVisitedState(unsigned int sessionID, unsigned char* data, int size) override;
    void RequestBestPath(unsigned int sessionID, unsigned char* data, int size) override;
    void RequestPlayerStats(unsigned int sessionID, unsigned char* data, int size) override;
    void PopUpDialog(unsigned int sessionID, unsigned int buttons) override;
    void RequestGroupPositions(unsigned int sessionID, unsigned char* data, int size) override;
    void SetMissionLog(unsigned int sessionID, unsigned char* data, int size) override;
    void SetInterfaceState(unsigned int sessionID, unsigned char* data, int size) override;
    void RequestRankLevel(unsigned int sessionID, unsigned char* data, int size) override;
    void InitiateTrade(unsigned int sessionID, unsigned int targetSessionID) override;
    void TerminateTrade(unsigned int sessionID, int reason) override;
    void AcceptTrade(unsigned int sessionID, bool accepted) override;
    void SetTradeMoney(unsigned int sessionID, unsigned long money) override;
    void AddTradeEquip(unsigned int sessionID, const EquipDesc& equip) override;
    void DelTradeEquip(unsigned int sessionID, const EquipDesc& equip) override;
    void RequestTrade(unsigned int sessionID, unsigned int targetSessionID) override;
    void StopTradeRequest(unsigned int sessionID) override;
    void ReqDifficultyScale(float scale, unsigned int sessionID) override;
    unsigned int GetServerID() override;
    const char* GetServerSig() override;
    void DumpPacketStats(const char* name) override;
    void Dock(const unsigned int& baseID, const unsigned int& sessionID) override;

    // Slot 92 (+0x170, .rdata:06d65d3c): IServerImpl's OWN virtual, not an IServer override.
    virtual void PushToServer(CDAPacket* packet);

    // --- IChatServer --- ?SubmitChat@IServerImpl@@UAEXUCHAT_ID@@KPBX0H@Z (0x06d191b0, RET 0x14)
    void SubmitChat(ChatID sender, unsigned long size, const void* data, ChatID target, int systemID) override;

    // ?GetServerStats@IServerImpl@@QAEXAAUServerStats@@@Z -- public NON-virtual
    // (.text:06d45af0..06d45b36).
    void GetServerStats(ServerStats& outStats);

    // ??0IServerImpl@@QAE@XZ (0x06cef560), ??0IServerImpl@@QAE@ABU0@@Z (0x06cef580),
    // ??4IServerImpl@@QAEAAU0@ABU0@@Z (0x06cef5b0). User-declared so the compiler does not
    // also generate and export move members retail does not have.
    IServerImpl() : Field_0x8(0) {}
    IServerImpl(const IServerImpl& other)
        : IServer(other), IChatServer(other), Field_0x8(other.Field_0x8) {}
    IServerImpl& operator=(const IServerImpl& other)
    {
        Field_0x8 = other.Field_0x8;
        return *this;
    }

private:
    // The sole data member: default/global construction writes zero; the copy
    // constructor and assignment preserve its DWORD without interpreting it. No other
    // function in server.dll is known to read or write it.
    unsigned int Field_0x8;
};

#pragma warning(pop)

// Server.dll's data export `Server` (undecorated, hence extern "C" and no G prefix).
extern "C" SERVER_API IServerImpl g_Server;  // retail: Server
