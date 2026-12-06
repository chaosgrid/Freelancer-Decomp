// rpclocal.dll's public ABI: IServerImpl, the g_Client and g_Server data exports and the four
// Get*Interface factories.
//
// Retail's rpclocal.dll exports 113 names; the list is below. IServerImpl here is a different
// struct of the same name as Server.dll's (IServerImpl.h).
//
// Retail: rpclocal.dll, class IServerImpl.

// Retail EXE\rpclocal.dll exports 113 names (dumpbin -exports), all of them the shape
// `__declspec(dllexport)` on a class produces, plus five C names:
//   1-6     ??0 / ??4 of IClient (IClient.h) and IServerImpl
//   7-9     ??_7IClient@@6B@, ??_7IServerImpl@@6BIChatServer@@@, ??_7IServerImpl@@6BIServer@@@
//   10-107  98 IServerImpl members: the 92 IServer slots, PushToServer (IServerImpl's own
//           virtual, slot 92), SubmitChat (IChatServer), and four
//           non-virtual ones (GetServerStats, HandleCharacterInfo, HandleDamageObject,
//           HandlePacket)
//   108     Client  (data, .data:0x06dbbcdc)      109  GetChatClientInterface (0xeec0)
//   110     GetChatServerInterface (0xf1d0)       111  GetClientInterface     (0xeeb0)
//   112     GetServerInterface     (0xf1c0)       113  Server  (data, .data:0x06dbbd28)
// Without a .def the linker numbers exports by name in ASCII order, which is the order
// above, so matching the NAME SET matches the ordinals too.
//
// Every declaration below is written so that it mangles to retail's decorated name --
// that is what fixes `struct` here (?..@IServerImpl@@QAE@ABU0@@Z: `U`), CHAT_ID, ServerStats,
// `class` CDAPacket / EquipDescList / CDAPCharacterInfo / CDAPDamageSpaceObj.
//
// Server.dll exports a different IServerImpl (IServerImpl.h), also used by
// RemoteClient. This proxy declaration is used by rpclocal and RemoteServer;
// the two IServerImpl declarations must never meet in one translation unit.
#pragma once

#include "Server/Pub.h"
#include "Server/IServer.h"
#include "IClient.h"        // RPCLOCAL_API, IClient

// The packet classes of the two HandleX exports, under the original's names; rpclocal and
// RemoteCommon define them.
class CDAPCharacterInfo;
class CDAPDamageSpaceObj;
// The packet-type registry (src/include/RPC/Packet.h); only a pointer to it is part of
// IServerImpl's layout, so a forward declaration is enough here.
class CPacketFactory;

// C4275: IServer / IChatServer are interfaces from Pub.h and are not exported
// themselves -- exactly as in retail, which exports no IServer / IChatServer symbol.
#pragma warning(push)
#pragma warning(disable : 4275)

// ===========================================================================
// IServerImpl -- retail .data:Server (0x06dbbd28): IServer vptr at +0x00
// (??_7IServerImpl@@6BIServer@@@, 0x06db3450), IChatServer vptr at +0x04
// (??_7IServerImpl@@6BIChatServer@@@, 0x06db3448), packet factory pointer at +0x08 -- the
// static initializer LAB_06d8f1a0 writes exactly those three dwords.
// ===========================================================================
struct RPCLOCAL_API IServerImpl : public IServer, public IChatServer {
    // Retail exports ??0IServerImpl@@QAE@XZ (0x1110), ??0IServerImpl@@QAE@ABU0@@Z (0x1130)
    // and ??4IServerImpl@@QAEAAU0@ABU0@@Z (0x1160). User-declared so the compiler does not
    // also generate and export move members retail does not have.
    IServerImpl();
    IServerImpl(const IServerImpl& other);
    IServerImpl& operator=(const IServerImpl& other);

    // --- IServer, slot order (Pub.h) ---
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
    void Hail(unsigned int objectID, unsigned int targetID, unsigned int systemID) override;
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
    void CommComplete(unsigned int senderID, unsigned int receiverID, unsigned int msgID, CommResult result) override;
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

    // --- IServerImpl's own virtual: slot 92 (+0x170, .rdata:06db35c0 -> 0x06d8f460) ---
    // IServer ends at slot 91 (Server.dll's IServer table .rdata:06d65d4c holds 92
    // _purecall entries), so this, the first virtual IServerImpl adds, lands at +0x170.
    virtual void PushToServer(CDAPacket* packet);

    // --- IChatServer ---
    void SubmitChat(ChatID senderID, unsigned long size, const void* msgData, ChatID targetID, int systemID) override;

    // --- non-virtual ("QAE") exports ---
    // ordinal 38, 0x06d8eae0: a bare RET 4 shared with OnConnect / SetActiveConnection.
    void GetServerStats(ServerStats& stats);
    // ordinal 41, 0x06d84490: the FLPACKET_SERVER_CHARACTERINFO receiver; caseD_3 of
    // HandlePacket calls it at 06d81715 with (packet, real client, 1).
    bool HandleCharacterInfo(CDAPCharacterInfo* packet, IClient* client, unsigned int clientID);
    // ordinal 42, 0x06d84c60: the FLPACKET_SERVER_DAMAGEOBJECT receiver as a member.
    // HandlePacket's caseD_5 inlines the same logic instead of calling it.
    bool HandleDamageObject(CDAPDamageSpaceObj* packet, IClient* client, unsigned int clientID);
    // ordinal 43, 0x06d81170: the client-bound packet dispatcher.
    void HandlePacket(CDAPacket* packet);

    CPacketFactory* GetPacketFactory() const { return m_PacketFactory; }

protected:
    // +0x08 -- the packet-type registry. Zeroed by every constructor (06d81119,
    // 06d8f1a0), filled by Startup from FUN_06d95e50 (06d8f2c9 MOV [EBP+0x8],EAX), read
    // untested by every serializing slot (e.g. 06d8d489 MOV ECX,[ESI+0x8] ahead of
    // CALL FUN_06d96300) and released by Shutdown (06d8f35d / 06d8f360). The copy
    // constructor and operator= copy the pointer as it is (06d81143 / 06d81166), no AddRef.
    CPacketFactory* m_PacketFactory;
};

#pragma warning(pop)

// ===========================================================================
// Data exports. Retail's names are the undecorated C names `Client` and `Server`; the port's
// g_Client and g_Server are extern "C" data exports as well.
//   g_Server (ordinal 113) -- the IServerImpl above; GetServerInterface (0x06d8f1c0) is
//          MOV EAX,.data:Server / RET, GetChatServerInterface (0x06d8f1d0) returns
//          .data:0x06dbbd2c == Server + 4.
//   g_Client (ordinal 108) -- rpclocal's IClient proxy (src/Network/RPCLocal/LocalClientProxy.cpp);
//          its concrete class is private to that file, so it is declared there, not here.
// ===========================================================================
// RemoteServer defines its concrete network subclass in its owning translation unit.
// Other consumers need only the IServerImpl prefix of this C data export.
#if !defined(REMOTESERVER_INSTANCE_DEFINITION)
extern "C" RPCLOCAL_API IServerImpl g_Server;  // retail: Server
#endif

// ===========================================================================
// Factories, __cdecl, undecorated. Pub.h already declares GetServerInterface /
// GetChatServerInterface as SERVER_API (Server.dll exports the same two names), which is
// dllimport inside rpclocal; redeclaring them dllexport here raises C4273 and the
// dllexport wins -- that is the intent, rpclocal defines its own.
// ===========================================================================
#pragma warning(push)
#pragma warning(disable : 4273)
extern "C" {
    RPCLOCAL_API IServer* __cdecl GetServerInterface();           // ordinal 112, 0x06d8f1c0
    RPCLOCAL_API void* __cdecl GetChatServerInterface();          // ordinal 110, 0x06d8f1d0
#if !defined(REMOTESERVER_EXPORTS)
    RPCLOCAL_API IClient* __cdecl GetClientInterface();           // ordinal 111, 0x06d8eeb0
    RPCLOCAL_API void* __cdecl GetChatClientInterface();          // ordinal 109, 0x06d8eec0
#endif
}
#pragma warning(pop)
