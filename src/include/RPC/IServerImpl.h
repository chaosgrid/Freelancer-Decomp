// rpclocal.dll's public ABI: IServerImpl, the g_Client and g_Server data exports and the four
// Get*Interface factories.
//
// rpclocal.dll exports 113 names. IServerImpl here is a different struct of the same name as
// Server.dll's (Server/IServerImpl.h).
//
// Retail: rpclocal.dll, class IServerImpl.

// The 113 exports are what `__declspec(dllexport)` on a class produces, plus five C names:
// the constructors and operator= of IClient (IClient.h) and IServerImpl, the IClient vtable
// and both IServerImpl vtables, 98 IServerImpl members (the IServer methods, PushToServer,
// SubmitChat and the four non-virtual GetServerStats, HandleCharacterInfo,
// HandleDamageObject and HandlePacket), the data objects Client and Server, and the four
// Get*Interface factories. Without a .def the linker numbers exports by name in ASCII
// order, so matching the name set matches the ordinals too.
//
// Every declaration below is written so that it mangles to the original's decorated name;
// that is what fixes `struct` here, ChatID, ServerStats, and `class` for CDAPacket,
// EquipDescList, CDAPCharacterInfo and CDAPDamageSpaceObj.
//
// Server.dll exports a different IServerImpl (IServerImpl.h), also used by
// RemoteClient. This proxy declaration is used by rpclocal and RemoteServer;
// the two IServerImpl declarations must never meet in one translation unit.
#pragma once

#include "Server/Pub.h"
#include "Server/IServer.h"
#include "IClient.h"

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
// IServerImpl -- rpclocal's IServer and IChatServer: each call is serialized into a packet
// through the packet factory, and HandlePacket dispatches the client-bound packets.
// ===========================================================================
struct RPCLOCAL_API IServerImpl : public IServer, public IChatServer {
    // The copy members are user-declared so the compiler does not also generate and export
    // move members the original does not have.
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

    // --- IServerImpl's own virtual ---
    // The first virtual IServerImpl adds; it follows IServer's methods in the table.
    virtual void PushToServer(CDAPacket* packet);

    // --- IChatServer ---
    void SubmitChat(ChatID senderID, unsigned long size, const void* msgData, ChatID targetID, int systemID) override;

    // --- non-virtual exports ---
    // Empty; the original shares the body with OnConnect and SetActiveConnection.
    void GetServerStats(ServerStats& stats);
    // The FLPACKET_SERVER_CHARACTERINFO receiver; HandlePacket calls it with (packet, real
    // client, 1).
    bool HandleCharacterInfo(CDAPCharacterInfo* packet, IClient* client, unsigned int clientID);
    // The FLPACKET_SERVER_DAMAGEOBJECT receiver as a member. HandlePacket inlines the same
    // logic instead of calling it.
    bool HandleDamageObject(CDAPDamageSpaceObj* packet, IClient* client, unsigned int clientID);
    // The client-bound packet dispatcher.
    void HandlePacket(CDAPacket* packet);

    CPacketFactory* GetPacketFactory() const { return m_PacketFactory; }

protected:
    // The packet-type registry. Zeroed by every constructor, filled by Startup, read
    // untested by every serializing method and released by Shutdown. The copy constructor
    // and operator= copy the pointer as it is, with no AddRef.
    CPacketFactory* m_PacketFactory;
};

#pragma warning(pop)

// ===========================================================================
// Data exports. The original's names are the undecorated C names `Client` and `Server`;
// g_Client and g_Server here are extern "C" data exports as well.
//   g_Server -- the IServerImpl above; GetServerInterface returns its address,
//          GetChatServerInterface its IChatServer subobject (g_Server + 4).
//   g_Client -- rpclocal's IClient proxy (src/Network/RPCLocal/LocalClientProxy.cpp);
//          its concrete class is private to that file, so it is declared there, not here.
// ===========================================================================
// RemoteServer defines its concrete network subclass in its owning translation unit.
// Other consumers need only the IServerImpl prefix of this C data export.
#if !defined(REMOTESERVER_INSTANCE_DEFINITION)
extern "C" RPCLOCAL_API IServerImpl g_Server;  // retail: Server
#endif

// ===========================================================================
// Factories, undecorated. Pub.h already declares GetServerInterface /
// GetChatServerInterface as SERVER_API (Server.dll exports the same two names), which is
// dllimport inside rpclocal; redeclaring them dllexport here raises C4273 and the
// dllexport wins -- that is the intent, rpclocal defines its own.
// ===========================================================================
#pragma warning(push)
#pragma warning(disable : 4273)
extern "C" {
    RPCLOCAL_API IServer* __cdecl GetServerInterface();
    RPCLOCAL_API void* __cdecl GetChatServerInterface();
#if !defined(REMOTESERVER_EXPORTS)
    RPCLOCAL_API IClient* __cdecl GetClientInterface();
    RPCLOCAL_API void* __cdecl GetChatClientInterface();
#endif
}
#pragma warning(pop)
