// IClientImpl: freelancer.exe's receiver of the server's IClient calls.
//
// One object carries both interfaces: the IClient vptr at +0 and the IChatClient vptr at +4 (126
// IClient entries); GetChatClientInterface returns the +4 sub-object of the same instance. The
// object (`Client`, ordinal 66) and the two getters live in client_exports.cpp; the slot bodies
// are split along retail's translation units, listed below.
//
// Retail: freelancer.exe, class IClientImpl (IClientS.cpp, 0053aaa0..0053e4a0).

#pragma once

// IClientImpl -- freelancer.exe's receiver of the server's IClient calls.
//
// Retail class IClientImpl (RTTI .data:00615bf0 ".?AVIClientImpl@@", reached from the
// complete-object locator .rdata:005e6670 that precedes its IClient vftable at
// .rdata:005e6674, 126 entries). ONE object carries both interfaces: the static initializer
// .text:005b0840 stores the IClient vptr (.rdata:005e6674) at .data:Client+0, the IChatClient
// vptr (.rdata:005e6668, one slot) at +4 and zero at +8, and GetChatClientInterface returns
// Client+4 -- the IChatClient sub-object of the same instance, not a second object. The
// object (`Client`, ordinal 66) and the two getters live in client_exports.cpp.
//
// The slot bodies are split along retail's translation units:
//   client_iclient_space.cpp -- IClientS.cpp (.text:0053aaa0..0053e4a0, the FDUMP path string
//                               .rdata:005dec60), the space side;
//   client_iclient.cpp       -- everything else: the GF mirror forwards (.text:00437510..
//                               00437b30), the player-state / chat / trade block (.text:
//                               005a5a60..005a64f0), the login forwards (.text:005a81f0..
//                               005a8240) and the three shared stubs (0052fba0, 00401e90,
//                               0051ca40).
//
// The argument COUNT of every slot is retail's RET n / 4 (rpc_iclient.h); the first argument
// is the client (connection) id, which almost no receiver reads.

#include "RPC/IClient.h"

#include <string>
#include <vector>

class IClientImpl : public IClient, public IChatClient
{
public:
    IClientImpl();

    // IClient, in slot order (rpc_iclient.h names each slot and its retail address).
    void SendCommonFireWeapon(unsigned int clientID, const FireWeaponInfo& info) override;
    void SendCommonActivateEquip(unsigned int clientID, const ActivateEquipInfo& info) override;
    void SendCommonActivateCruise(unsigned int clientID, const ActivateCruiseInfo& info) override;
    void SendCommonActivateThrusters(unsigned int clientID, const ActivateThrustersInfo& info) override;
    void SendCommonSetTarget(unsigned int clientID, const SetTargetInfo& info) override;
    void SendCommonTractorObjects(unsigned int clientID, const TractorObjectsInfo& info) override;
    void SendCommonGoTradeLane(unsigned int clientID, const GoTradelaneInfo& info) override;
    void SendCommonStopTradeLane(unsigned int clientID, unsigned int shipID, unsigned int tradelaneRing1,
                                 unsigned int tradelaneRing2) override;
    void SendCommonJettisonCargo(unsigned int clientID, const JettisonCargoInfo& info) override;
    void PushToClient(unsigned int clientID, CDAPacket* packet) override;
    bool Startup(unsigned int maxPlayers, unsigned int port) override;
    void OnConnect(unsigned int clientID) override;
    void SendServerLoginResponse(unsigned int clientID, const unsigned char& status) override;
    void SendServerCharacterInfo(unsigned int clientID, const CharacterSet& characters) override;
    void SendServerCharSelectVerified(unsigned int clientID, const ServerCharSelectVerifiedInfo& info) override;
    void Shutdown() override;
    int Update() override;
    void DisconnectClient(unsigned int clientID) override;
    unsigned int GetSendQSize(unsigned int clientID) override;
    unsigned int GetSendQBytes(unsigned int clientID) override;
    double GetLinkSaturation(unsigned int clientID) override;
    void SendServerSetShipArch(unsigned int clientID, unsigned int shipArchID) override;
    void SendServerSetHullStatus(unsigned int clientID, float hullStatus) override;
    void SendServerSetCollisionGroups(unsigned int clientID, const std::list<CollisionGroupDesc>& groups) override;
    void SendServerSetEquipment(unsigned int clientID, const EquipDescVector& equipment) override;
    void SendServerSetCargo(unsigned int clientID, const EquipDescVector& cargo) override;
    void SendServerSetAddItem(unsigned int clientID, int addResult, const EquipDesc& item) override;
    void SendServerSetRemoveItem(unsigned int clientID, int removeResult, unsigned short itemID,
                                 int count) override;
    void SendServerSetStartRoom(unsigned int clientID, unsigned int baseID, unsigned int roomID) override;
    void SendServerGFDestroyCharacter(unsigned int clientID, unsigned int roomID, unsigned int key) override;
    void SendServerGFUpdateChar(unsigned int clientID, const unsigned char* data, unsigned int size) override;
    void SendServerGFCompleteCharList(unsigned int clientID, unsigned int roomID) override;
    void SendServerGFScriptBehavior(unsigned int clientID, const unsigned char* data, unsigned int size) override;
    void SendServerGFDestroyScriptBehavior(unsigned int clientID, unsigned int roomID,
                                           unsigned int behaviorID) override;
    void SendServerGFCompleteScriptBehaviorList(unsigned int clientID, unsigned int roomID) override;
    void SendServerGFUpdateAmbientScript(unsigned int clientID, const unsigned char* data,
                                         unsigned int size) override;
    void SendServerGFDestroyAmbientScript(unsigned int clientID, unsigned int roomID, unsigned int key) override;
    void SendServerGFCompleteAmbientScriptList(unsigned int clientID, unsigned int roomID) override;
    void SendServerGFDestroyMissionComputer(unsigned int clientID, unsigned int baseID, unsigned int key) override;
    void SendServerGFUpdateMissionComputer(unsigned int clientID, const unsigned char* data,
                                           unsigned int size) override;
    void SendServerGFCompleteMissionComputerList(unsigned int clientID, unsigned int baseID) override;
    void SendServerGFMissionVendorAcceptance(unsigned int clientID, const unsigned char* data,
                                             unsigned int size) override;
    void SendServerGFMissionVendorWhyEmpty(unsigned int clientID, unsigned int reason) override;
    void SendServerGFDestroyNewsBroadcast(unsigned int clientID, unsigned int baseID, unsigned int key) override;
    void SendServerGFUpdateNewsBroadcast(unsigned int clientID, const unsigned char* data,
                                         unsigned int size) override;
    void SendServerGFCompleteNewsBroadcastList(unsigned int clientID, unsigned int baseID) override;
    void SendServerCreateSolar(unsigned int clientID, const CSolarCreateInfo& info) override;
    void SendServerCreateShip(unsigned int clientID, const CShipCreateInfo& info) override;
    void SendServerCreateLoot(unsigned int clientID, const ServerCreateLootRequest& info) override;
    void SendServerCreateMine(unsigned int clientID, const ServerCreateProjectileInfo& info) override;
    void SendServerCreateGuided(const unsigned int& clientID, const ServerCreateGuidedInfo& info) override;
    void SendServerCreateCounter(const unsigned int& clientID, const ServerCreateProjectileInfo& info) override;
    void SendServerExplodeAsteroidMine(unsigned int clientID, const MineExplosion& info) override;
    void SendServerSetGuidedTarget(unsigned int clientID, unsigned int guidedID, unsigned int targetID,
                                   unsigned short targetSubObjID) override;
    void SendCommonUpdateObject(unsigned int clientID, const CommonUpdateObjectInfo& info) override;
    void SendServerDestroyObject(unsigned int clientID, const ServerDestroyObjectInfo& info) override;
    void SendServerActivateObject(unsigned int clientID, const PayloadServerActivateObject& info) override;
    void SendServerSystemSwitchOut(unsigned int clientID, const ServerSystemSwitchOutInfo& info) override;
    void SendServerSystemSwitchIn(unsigned int clientID, const PayloadServerSystemSwitchIn& info) override;
    void SendServerLand(unsigned int clientID, const ServerLandInfo& info) override;
    void SendServerLaunch(unsigned int clientID, const ServerLaunchInfo& info) override;
    void SendServerRequestCreateShipResp(unsigned int clientID, bool success, unsigned int shipID) override;
    void SendServerRequestSpaceScript(unsigned int clientID, const ServerRequestSpaceScriptInfo& info) override;
    void SendServerDamageObject(unsigned int clientID, unsigned int objectID, const DamageList& damage) override;
    void SendServerItemTractored(unsigned int clientID, const PayloadServerItemTractored& info) override;
    void SendServerUseItem(unsigned int clientID, const PayloadServerUseItem& info) override;
    void SendServerSetReputation(unsigned int clientID, const ServerSetReputationInfo& info) override;
    void SendServerAdjustAttitude(unsigned int clientID, const PayloadServerAdjustAttitude& info) override;
    void SendServerSendComm(unsigned int clientID, unsigned int senderID, unsigned int receiverID,
                            unsigned int voiceID, Costume commCostume, unsigned int captionIDs,
                            const unsigned int* textIDs, int textCount, unsigned int permutationIDs, float duration,
                            bool receiverIsOwnShip) override;
    void SendServerSendNNMessage(unsigned int clientID, unsigned int messageID) override;
    void SendServerSetMissionMessage(const unsigned int& clientID, const SetMissionMessageInfo& message) override;
    void SendServerReplaceMissionObjective(const unsigned int& clientID,
                                           const ServerReplaceMissionObjectiveInfo& info) override;
    void SendServerSetMissionObjectives(const unsigned int& clientID,
                                        const ServerSetMissionObjectivesInfo& info) override;
    void SendServerSetMissionObjectiveState(const unsigned int& clientID,
                                            const ServerMissionObjectiveStateInfo& info) override;
    void SendServerMissionSaveA(unsigned int clientID, unsigned long missionID) override;
    void SendServerMarkObj(const unsigned int& clientID, unsigned int objectID, int markType) override;
    void SendServerCfgInterfaceNotification(const unsigned int& clientID,
                                            const PayloadServerCfgInterfaceNotification& info) override;
    void SendServerSetCash(const unsigned int& clientID, int cash) override;
    void SendServerSetNumKills(const unsigned int& clientID, int numKills) override;
    void SendServerSetMissionSuccesses(const unsigned int& clientID, int numSuccesses) override;
    void SendServerSetMissionFailures(const unsigned int& clientID, int numFailures) override;
    void SendServerLoadHint(const unsigned int& clientID, CBaseHint* hint) override;
    void SendServerSetGroupFeelings(unsigned int clientID, const ServerSetGroupFeelingsInfo& info) override;
    void SendServerRequestReturned(const unsigned int& clientID, unsigned int shipID, int requestType,
                                   int response, int extra) override;
    void SendServerRepairObject(unsigned int clientID, const ServerRepairObjectInfo& info) override;
    void SendServerRemoteObjectCargoUpdate(const unsigned int& clientID, unsigned int objectID,
                                           const EquipDescVector& cargo, unsigned char flag) override;
    void SendServerObjectCargoUpdate(const unsigned int& clientID, unsigned int objectID,
                                     const EquipDesc& item) override;
    void SendServerBurnFuse(const unsigned int& clientID, const ServerBurnFuseInfo& info) override;
    void SendServerSetCamera(const unsigned int& clientID, const PayloadServerSetCamera& info) override;
    void SendServerRevertCamera(const unsigned int& clientID) override;
    void SendServerSetStoryCue(const unsigned int& clientID, const unsigned int& cueID) override;
    void SendCommonSetWeaponGroup(unsigned int clientID, const unsigned char* data, unsigned int size) override;
    void SendCommonSetVisitedState(unsigned int clientID, unsigned char* data, unsigned int size) override;
    void SendCommonRequestBestPath(unsigned int clientID, const unsigned char* data, unsigned int size) override;
    void SendCommonRequestPlayerStats(unsigned int clientID, const unsigned char* data, unsigned int size) override;
    void SendCommonPopUpDialog(unsigned int clientID, const FmtStr& title, const FmtStr& text,
                               unsigned int buttons) override;
    void SendCommonRequestGroupPositions(unsigned int clientID, unsigned char* data, unsigned int size) override;
    void SendCommonSetMissionLog(unsigned int clientID, unsigned char* data, unsigned int size) override;
    void SendCommonSetInterfaceState(unsigned int clientID, unsigned char* data, unsigned int size) override;
    void SendCommonRequestRankLevel(unsigned int clientID, unsigned char* data, unsigned int size) override;
    void SendServerSetDirective(const unsigned int& clientID, const PayloadServerSetDirective& info) override;
    void SendCommonPlayerTradeInitiateTrade(unsigned int clientID, unsigned int shipID) override;
    void SendCommonPlayerTradeTerminateTrade(unsigned int clientID, int reason) override;
    void SendCommonPlayerTradeAcceptTrade(unsigned int clientID, unsigned int shipID, bool accepted) override;
    void SendCommonPlayerTradeSetTradeMoney(unsigned int clientID, unsigned int shipID, unsigned long money) override;
    void SendCommonPlayerTradeAddTradeEquip(unsigned int clientID, unsigned int shipID, const EquipDesc& item) override;
    void SendCommonPlayerTradeDelTradeEquip(unsigned int clientID, unsigned int shipID, const EquipDesc& item) override;
    void SendCommonPlayerTradeRequestTrade(unsigned int clientID, unsigned int shipID) override;
    void SendCommonPlayerTradeStopTradeRequest(unsigned int clientID, unsigned int shipID) override;
    void SendServerScanNotify(unsigned int clientID, unsigned int scannerID, unsigned int goodID) override;
    void SendServerPlayerListAdd(unsigned int clientID, const wchar_t* name, unsigned int playerID,
                                 bool alreadyPresent) override;
    void SendServerPlayerListRemove(unsigned int clientID, unsigned int playerID) override;
    void SendServerPlayerListClear(unsigned int clientID) override;
    void SendServerMiscObjUpdateObjectGroup(unsigned int clientID, unsigned int objectID,
                                            unsigned int groupID) override;
    void SendServerMiscObjUpdateMission(unsigned int clientID, unsigned int missionID,
                                        unsigned int missionSetBy) override;
    void SendServerMiscObjUpdateMotd(unsigned int clientID, const std::wstring& motd) override;
    void SendServerMiscObjUpdateAffiliation(unsigned int clientID, unsigned int objectID,
                                            unsigned int affiliation) override;
    void SendServerMiscObjUpdateRank(unsigned int clientID, unsigned int playerID, int rank) override;
    void SendServerMiscObjUpdatePlayerGroup(unsigned int clientID, unsigned int playerID,
                                            unsigned int groupID) override;
    void SendServerMiscObjUpdateSystem(unsigned int clientID, unsigned int playerID, unsigned int systemID) override;
    void SendServerMiscObjUpdateFormation(unsigned int clientID, const std::vector<unsigned int>& memberIDs) override;
    void SendServerFormationUpdate(unsigned int clientID, unsigned int leaderID, const Vector& offset) override;
    void SendServerSetMusic(unsigned int clientID, unsigned int spaceMusic, unsigned int dangerMusic,
                            unsigned int battleMusic, unsigned int overrideMusic, bool flag, float fade) override;
    void SendServerCancelMusic(unsigned int clientID) override;
    void SendServerPlaySoundEffect(unsigned int clientID, unsigned int soundID) override;
    void DumpPacketStats(const char* name) override;

    // IChatClient slot 0 (retail .text:005a6250, ch1 CHATMSG).
    void SendCommonChatMsg(ChatID targetID, ChatID senderID, unsigned long size, const void* data) override;

    // +0x08, zeroed by .text:005b0840; no other reference to .data:0067ea6c in the retail
    // listing.
    unsigned int Field_0x08;
};
static_assert(sizeof(IClientImpl) == 0x0c, "retail Client spans .data:0067ea64..0067ea6f");

// Only the Client data object crosses this boundary; the class has no export attribute.
#if defined(FREELANCER_EXPORTS)
#define FREELANCER_CLIENT_DATA_API __declspec(dllexport)
#else
#define FREELANCER_CLIENT_DATA_API __declspec(dllimport)
#endif

extern "C" FREELANCER_CLIENT_DATA_API IClientImpl g_Client;  // retail: Client
