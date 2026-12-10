// CClientImpl, RemoteClient's implementation of IClient and IChatClient: the object Server.dll
// calls to send to remote players over the network. It holds the packet factory, the DirectPlay
// host and the proxies of up to 128 connected clients. RemoteClient.dll runs in the server
// process; the game client talks to a remote server through RemoteServer.dll.
//
// Retail: RemoteClient.dll, class CClientImpl.

#pragma once

#include "RPC/IClient.h"

class CClientImpl : public IClient, public IChatClient {
public:
    CClientImpl();
    ~CClientImpl();

    class CPacketFactory* GetPacketFactory() const { return m_PacketFactory; }
    class CDPServer* GetHost() const { return m_Host; }
    class CDPClientProxy* GetClientProxy(unsigned int index) const { return m_ClientProxies[index]; }
    void SetClientProxy(unsigned int index, class CDPClientProxy* proxy) { m_ClientProxies[index] = proxy; }
    int GetNumClients() const { return m_NumClients; }
    void CountClient() { ++m_NumClients; }

private:
    class CPacketFactory* m_PacketFactory;
    class CDPServer* m_Host;
    class CDPClientProxy* m_ClientProxies[128];
    int m_NumClients;
    // The original has a field here that nothing reads or writes.
    unsigned int Field_0x214;
    bool m_Started;

public:
    CDPClientProxy* FindProxy(unsigned int clientID) const;

    virtual void SendCommonFireWeapon(unsigned int clientID, const FireWeaponInfo& info) override;
    virtual void SendCommonActivateEquip(unsigned int clientID, const ActivateEquipInfo& info) override;
    virtual void SendCommonActivateCruise(unsigned int clientID, const ActivateCruiseInfo& info) override;
    virtual void SendCommonActivateThrusters(unsigned int clientID, const ActivateThrustersInfo& info) override;
    virtual void SendCommonSetTarget(unsigned int clientID, const SetTargetInfo& info) override;
    virtual void SendCommonTractorObjects(unsigned int clientID, const TractorObjectsInfo& info) override;
    virtual void SendCommonGoTradeLane(unsigned int clientID, const GoTradelaneInfo& info) override;
    virtual void SendCommonStopTradeLane(unsigned int clientID, unsigned int shipID,
                                         unsigned int tradelaneRing1, unsigned int tradelaneRing2) override;
    virtual void SendCommonJettisonCargo(unsigned int clientID, const JettisonCargoInfo& info) override;
    virtual void PushToClient(unsigned int clientID, CDAPacket* packet) override;
    virtual bool Startup(unsigned int maxPlayers, unsigned int port) override;
    virtual void OnConnect(unsigned int clientID) override;
    virtual void SendServerLoginResponse(unsigned int clientID, const unsigned char& status) override;
    virtual void SendServerCharacterInfo(unsigned int clientID, const CharacterSet& characters) override;
    virtual void SendServerCharSelectVerified(unsigned int clientID, const ServerCharSelectVerifiedInfo& info) override;
    virtual void Shutdown() override;
    virtual int Update() override;
    virtual void DisconnectClient(unsigned int clientID) override;
    virtual unsigned int GetSendQSize(unsigned int clientID) override;
    virtual unsigned int GetSendQBytes(unsigned int clientID) override;
    virtual double GetLinkSaturation(unsigned int clientID) override;
    virtual void SendServerSetShipArch(unsigned int clientID, unsigned int shipArchID) override;
    virtual void SendServerSetHullStatus(unsigned int clientID, float hullStatus) override;
    virtual void SendServerSetCollisionGroups(unsigned int clientID, const std::list<CollisionGroupDesc>& groups) override;
    virtual void SendServerSetEquipment(unsigned int clientID, const EquipDescVector& equipment) override;
    virtual void SendServerSetCargo(unsigned int clientID, const EquipDescVector& cargo) override;
    virtual void SendServerSetAddItem(unsigned int clientID, int addResult, const EquipDesc& item) override;
    virtual void SendServerSetRemoveItem(unsigned int clientID, int removeResult, unsigned short itemID, int count) override;
    virtual void SendServerSetStartRoom(unsigned int clientID, unsigned int baseID, unsigned int roomID) override;
    virtual void SendServerGFDestroyCharacter(unsigned int clientID, unsigned int roomID, unsigned int key) override;
    virtual void SendServerGFUpdateChar(unsigned int clientID, const unsigned char* data, unsigned int size) override;
    virtual void SendServerGFCompleteCharList(unsigned int clientID, unsigned int roomID) override;
    virtual void SendServerGFScriptBehavior(unsigned int clientID, const unsigned char* data, unsigned int size) override;
    virtual void SendServerGFDestroyScriptBehavior(unsigned int clientID, unsigned int roomID, unsigned int behaviorID) override;
    virtual void SendServerGFCompleteScriptBehaviorList(unsigned int clientID, unsigned int roomID) override;
    virtual void SendServerGFUpdateAmbientScript(unsigned int clientID, const unsigned char* data, unsigned int size) override;
    virtual void SendServerGFDestroyAmbientScript(unsigned int clientID, unsigned int roomID, unsigned int key) override;
    virtual void SendServerGFCompleteAmbientScriptList(unsigned int clientID, unsigned int roomID) override;
    virtual void SendServerGFDestroyMissionComputer(unsigned int clientID, unsigned int baseID, unsigned int key) override;
    virtual void SendServerGFUpdateMissionComputer(unsigned int clientID, const unsigned char* data, unsigned int size) override;
    virtual void SendServerGFCompleteMissionComputerList(unsigned int clientID, unsigned int baseID) override;
    virtual void SendServerGFMissionVendorAcceptance(unsigned int clientID, const unsigned char* data, unsigned int size) override;
    virtual void SendServerGFMissionVendorWhyEmpty(unsigned int clientID, unsigned int reason) override;
    virtual void SendServerGFDestroyNewsBroadcast(unsigned int clientID, unsigned int baseID, unsigned int key) override;
    virtual void SendServerGFUpdateNewsBroadcast(unsigned int clientID, const unsigned char* data, unsigned int size) override;
    virtual void SendServerGFCompleteNewsBroadcastList(unsigned int clientID, unsigned int baseID) override;
    virtual void SendServerCreateSolar(unsigned int clientID, const CSolarCreateInfo& info) override;
    virtual void SendServerCreateShip(unsigned int clientID, const CShipCreateInfo& info) override;
    virtual void SendServerCreateLoot(unsigned int clientID, const ServerCreateLootRequest& info) override;
    virtual void SendServerCreateMine(unsigned int clientID, const ServerCreateProjectileInfo& info) override;
    virtual void SendServerCreateGuided(const unsigned int& clientID, const ServerCreateGuidedInfo& info) override;
    virtual void SendServerCreateCounter(const unsigned int& clientID, const ServerCreateProjectileInfo& info) override;
    virtual void SendServerExplodeAsteroidMine(unsigned int clientID, const MineExplosion& info) override;
    virtual void SendServerSetGuidedTarget(unsigned int clientID, unsigned int guidedID, unsigned int targetID,
                                           unsigned short targetSubObjID) override;
    virtual void SendCommonUpdateObject(unsigned int clientID, const CommonUpdateObjectInfo& info) override;
    virtual void SendServerDestroyObject(unsigned int clientID, const ServerDestroyObjectInfo& info) override;
    virtual void SendServerActivateObject(unsigned int clientID, const PayloadServerActivateObject& info) override;
    virtual void SendServerSystemSwitchOut(unsigned int clientID, const ServerSystemSwitchOutInfo& info) override;
    virtual void SendServerSystemSwitchIn(unsigned int clientID, const PayloadServerSystemSwitchIn& info) override;
    virtual void SendServerLand(unsigned int clientID, const ServerLandInfo& info) override;
    virtual void SendServerLaunch(unsigned int clientID, const ServerLaunchInfo& info) override;
    virtual void SendServerRequestCreateShipResp(unsigned int clientID, bool success, unsigned int shipID) override;
    virtual void SendServerRequestSpaceScript(unsigned int clientID, const ServerRequestSpaceScriptInfo& info) override;
    virtual void SendServerDamageObject(unsigned int clientID, unsigned int objectID, const DamageList& damage) override;
    virtual void SendServerItemTractored(unsigned int clientID, const PayloadServerItemTractored& info) override;
    virtual void SendServerUseItem(unsigned int clientID, const PayloadServerUseItem& info) override;
    virtual void SendServerSetReputation(unsigned int clientID, const ServerSetReputationInfo& info) override;
    virtual void SendServerAdjustAttitude(unsigned int clientID, const PayloadServerAdjustAttitude& info) override;
    virtual void SendServerSendComm(unsigned int clientID, unsigned int senderID, unsigned int receiverID,
                                    unsigned int voiceID, Costume commCostume, unsigned int captionIDs,
                                    const unsigned int* textIDs, int textCount, unsigned int permutationIDs,
                                    float duration, bool receiverIsOwnShip) override;
    virtual void SendServerSendNNMessage(unsigned int clientID, unsigned int messageID) override;
    virtual void SendServerSetMissionMessage(const unsigned int& clientID, const SetMissionMessageInfo& message) override;
    virtual void SendServerReplaceMissionObjective(const unsigned int& clientID,
                                                   const ServerReplaceMissionObjectiveInfo& info) override;
    virtual void SendServerSetMissionObjectives(const unsigned int& clientID,
                                                const ServerSetMissionObjectivesInfo& info) override;
    virtual void SendServerSetMissionObjectiveState(const unsigned int& clientID,
                                                    const ServerMissionObjectiveStateInfo& info) override;
    virtual void SendServerMissionSaveA(unsigned int clientID, unsigned long missionID) override;
    virtual void SendServerMarkObj(const unsigned int& clientID, unsigned int objectID, int markType) override;
    virtual void SendServerCfgInterfaceNotification(const unsigned int& clientID,
                                                    const PayloadServerCfgInterfaceNotification& info) override;
    virtual void SendServerSetCash(const unsigned int& clientID, int cash) override;
    virtual void SendServerSetNumKills(const unsigned int& clientID, int numKills) override;
    virtual void SendServerSetMissionSuccesses(const unsigned int& clientID, int numSuccesses) override;
    virtual void SendServerSetMissionFailures(const unsigned int& clientID, int numFailures) override;
    virtual void SendServerLoadHint(const unsigned int& clientID, CBaseHint* hint) override;
    virtual void SendServerSetGroupFeelings(unsigned int clientID, const ServerSetGroupFeelingsInfo& info) override;
    virtual void SendServerRequestReturned(const unsigned int& clientID, unsigned int shipID, int requestType,
                                           int response, int extra) override;
    virtual void SendServerRepairObject(unsigned int clientID, const ServerRepairObjectInfo& info) override;
    virtual void SendServerRemoteObjectCargoUpdate(const unsigned int& clientID, unsigned int objectID,
                                                   const EquipDescVector& cargo, unsigned char flag) override;
    virtual void SendServerObjectCargoUpdate(const unsigned int& clientID, unsigned int objectID,
                                             const EquipDesc& item) override;
    virtual void SendServerBurnFuse(const unsigned int& clientID, const ServerBurnFuseInfo& info) override;
    virtual void SendServerSetCamera(const unsigned int& clientID, const PayloadServerSetCamera& info) override;
    virtual void SendServerRevertCamera(const unsigned int& clientID) override;
    virtual void SendServerSetStoryCue(const unsigned int& clientID, const unsigned int& cueID) override;
    virtual void SendCommonSetWeaponGroup(unsigned int clientID, const unsigned char* data, unsigned int size) override;
    virtual void SendCommonSetVisitedState(unsigned int clientID, unsigned char* data, unsigned int size) override;
    virtual void SendCommonRequestBestPath(unsigned int clientID, const unsigned char* data, unsigned int size) override;
    virtual void SendCommonRequestPlayerStats(unsigned int clientID, const unsigned char* data, unsigned int size) override;
    virtual void SendCommonPopUpDialog(unsigned int clientID, const FmtStr& title, const FmtStr& text,
                                       unsigned int buttons) override;
    virtual void SendCommonRequestGroupPositions(unsigned int clientID, unsigned char* data, unsigned int size) override;
    virtual void SendCommonSetMissionLog(unsigned int clientID, unsigned char* data, unsigned int size) override;
    virtual void SendCommonSetInterfaceState(unsigned int clientID, unsigned char* data, unsigned int size) override;
    virtual void SendCommonRequestRankLevel(unsigned int clientID, unsigned char* data, unsigned int size) override;
    virtual void SendServerSetDirective(const unsigned int& clientID, const PayloadServerSetDirective& info) override;
    virtual void SendCommonPlayerTradeInitiateTrade(unsigned int clientID, unsigned int shipID) override;
    virtual void SendCommonPlayerTradeTerminateTrade(unsigned int clientID, int reason) override;
    virtual void SendCommonPlayerTradeAcceptTrade(unsigned int clientID, unsigned int shipID, bool accepted) override;
    virtual void SendCommonPlayerTradeSetTradeMoney(unsigned int clientID, unsigned int shipID, unsigned long money) override;
    virtual void SendCommonPlayerTradeAddTradeEquip(unsigned int clientID, unsigned int shipID, const EquipDesc& item) override;
    virtual void SendCommonPlayerTradeDelTradeEquip(unsigned int clientID, unsigned int shipID, const EquipDesc& item) override;
    virtual void SendCommonPlayerTradeRequestTrade(unsigned int clientID, unsigned int shipID) override;
    virtual void SendCommonPlayerTradeStopTradeRequest(unsigned int clientID, unsigned int shipID) override;
    virtual void SendServerScanNotify(unsigned int clientID, unsigned int scannerID, unsigned int goodID) override;
    virtual void SendServerPlayerListAdd(unsigned int clientID, const wchar_t* name, unsigned int playerID,
                                         bool alreadyPresent) override;
    virtual void SendServerPlayerListRemove(unsigned int clientID, unsigned int playerID) override;
    virtual void SendServerPlayerListClear(unsigned int clientID) override;
    virtual void SendServerMiscObjUpdateObjectGroup(unsigned int clientID, unsigned int objectID, unsigned int groupID) override;
    virtual void SendServerMiscObjUpdateMission(unsigned int clientID, unsigned int missionID, unsigned int missionSetBy) override;
    virtual void SendServerMiscObjUpdateMotd(unsigned int clientID, const std::wstring& motd) override;
    virtual void SendServerMiscObjUpdateAffiliation(unsigned int clientID, unsigned int objectID,
                                                    unsigned int affiliation) override;
    virtual void SendServerMiscObjUpdateRank(unsigned int clientID, unsigned int playerID, int rank) override;
    virtual void SendServerMiscObjUpdatePlayerGroup(unsigned int clientID, unsigned int playerID, unsigned int groupID) override;
    virtual void SendServerMiscObjUpdateSystem(unsigned int clientID, unsigned int playerID, unsigned int systemID) override;
    virtual void SendServerMiscObjUpdateFormation(unsigned int clientID, const std::vector<unsigned int>& memberIDs) override;
    virtual void SendServerFormationUpdate(unsigned int clientID, unsigned int leaderID, const Vector& offset) override;
    virtual void SendServerSetMusic(unsigned int clientID, unsigned int spaceMusic, unsigned int dangerMusic,
                                    unsigned int battleMusic, unsigned int overrideMusic, bool flag,
                                    float fade) override;
    virtual void SendServerCancelMusic(unsigned int clientID) override;
    virtual void SendServerPlaySoundEffect(unsigned int clientID, unsigned int soundID) override;
    virtual void DumpPacketStats(const char* name) override;
    virtual void SendCommonChatMsg(ChatID targetID, ChatID senderID, unsigned long size, const void* data) override;
};

extern "C" __declspec(dllexport) CClientImpl g_Client;  // retail: Client

CDPServer* CreateRemoteClientHost();

struct IServer;
class IChatServer;

// Transport.cpp: the server the received calls are handed to.
IServer* RemoteClientGetServer();
IChatServer* RemoteClientGetChatServer();
// Transport.cpp: Server.dll accepted the login of clientID's connection; from now
// on its proxy lets every client packet type through, not only FLPACKET_CLIENT_LOGIN.
void RemoteClientMarkLoginAccepted(unsigned int clientID);
// FLServerPacketHandler.cpp: decodes one received packet and makes the call.
void HandleClientPacket(unsigned int clientID, class CDAPacket* packet);
