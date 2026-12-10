// IClient and IChatClient: the RPC client-side interfaces that Server.dll calls to send every
// event to a player (126 IClient methods).
//
// rpclocal.dll exports the abstract IClient and also ships its own concrete IClient (`Client`).
// GetClientInterface is exported by freelancer.exe and by rpclocal.dll.
//
// Retail: rpclocal.dll, class IClient.

// Who exports GetClientInterface:
//   * freelancer.exe. IServerImpl::Startup saves the caller module path from SStartupInfo,
//     and IClient::Startup loads that module to obtain the real client interface.
//   * rpclocal.dll, the copy Server.dll receives: Startup overwrites SStartupInfo.modulePath
//     with rpclocal's own module path before calling Server::Startup.
//
// Almost every IClient method is a packet sender: it allocates a CDAPacket through the packet
// factory for its channel and opcode, fills the payload and hands the packet to PushToClient.
// The channel, opcode and FLPACKET_* name in each comment below are the packet's entry in the
// packet registry; see src/Network/RPCLocal/PacketRegistry.cpp for the whole registry.
//
// NAMES. The original has no names for the IClient members (rpclocal exports only the ctor,
// operator= and vftable), so every name here follows one rule:
//   * a packet sender is `Send` + the channel word of its FLPACKET_* registry string
//     (COMMON = channel 1, SERVER = channel 2) + the rest of that string in PascalCase:
//     FLPACKET_COMMON_FIREWEAPON -> SendCommonFireWeapon, FLPACKET_SERVER_SET_CAMERA ->
//     SendServerSetCamera. Run-together words are split where English splits them; the
//     abbreviations the original itself spells out elsewhere are kept as it spells them
//     (GF as in IServerImpl::GFGoodBuy, NN as in pub::Player::SendNNMessage, Msg, Obj,
//     Arch, Resp, Cfg). When several methods send ONE packet type (PLAYER_TRADE,
//     PLAYERLIST, MISCOBJUPDATE) the packet name gets a suffix: for PLAYER_TRADE the name
//     of the IServerImpl method that sends the same sub-type the other way
//     (IServerImpl::InitiateTrade writes 0x01, ... IServerImpl::StopTradeRequest writes
//     0x80); for the other two the field the method carries.
//   * the few non-senders are named after what they do, mirroring the IServerImpl name of
//     the same role where one exists (PushToServer -> PushToClient, Startup, Shutdown,
//     Update, OnConnect, DumpPacketStats) and DALib's CDPClientProxy names that
//     RemoteClient.dll calls (GetSendQSize, GetSendQBytes, GetLinkSaturation, Disconnect).
//
// TYPES. The argument count is the original's (a by-value Costume takes 13 dwords).
// Argument types follow rpclocal's sender, freelancer.exe's receiver and Server.dll's caller.
// Conventions:
//   * clientID is the connection/session id the packet goes to. rpclocal's PushToClient
//     never reads it; RemoteClient's hands it to DALib. Twenty-one senders take it BY
//     REFERENCE (`const unsigned int&`): they dereference it before calling PushToClient,
//     and rpclocal's receiver passes the address of a stack/static 1 for exactly those.
//   * a struct the callee always dereferences and never null-tests is `const T&`; the
//     callee only reads it. Pointers remain where the original tests for null (packet,
//     name), where a caller passes null (LoadHint's hint), or the argument is an array
//     (textIDs) or a byte block whose ownership moves.
//   * byte blocks: `const unsigned char* data, unsigned int size` when the sender copies
//     or borrows them; `unsigned char* data` when the packet TAKES the caller's
//     operator-new block over and frees it in its destructor (channel 1 opcodes
//     0x13/0x17/0x19/0x1a/0x1c, see PayloadCommonBuffer in src/Network/RPCLocal/Payloads.h).
#pragma once

#include <list>
#include <string>
#include <vector>

class CDAPacket;

// Argument types. Every one is complete elsewhere; this header only names them, so the
// class-key of each declaration matches its definition.
class CharacterSet;                        // CharacterSet.h
class Vector;                               // INIReader.h
struct CBaseHint;                            // BaseProperties.h (COMMON_API)
struct ChatID;                             // IServerTypes.h (by value)
struct CollisionGroupDesc;                  // Archetype.h (COMMON_API)
struct Costume;                             // Costume.h (by value, 13 dwords)
struct SetMissionMessageInfo;                  // IClientArgs.h
struct CShipCreateInfo;                     // CreateInfo.h
struct CSolarCreateInfo;                    // CreateInfo.h
struct DamageList;                          // DamageList.h (COMMON_API)
struct EquipDesc;                           // EquipDesc.h (COMMON_API)
struct EquipDescVector;                     // EquipDesc.h (COMMON_API)
struct CommonUpdateObjectInfo;             // IClientArgs.h
struct MineExplosion;                      // IClientArgs.h
struct FmtStr;                              // FmtStr.h
struct PayloadServerActivateObject;        // IClientArgs.h
struct PayloadServerItemTractored;         // IClientArgs.h
struct PayloadServerSetDirective;          // IClientArgs.h
struct PayloadServerSystemSwitchIn;        // IClientArgs.h
struct PayloadServerUseItem;               // IClientArgs.h
struct ServerBurnFuseInfo;                 // IClientArgs.h
struct ServerCharSelectVerifiedInfo;       // IClientArgs.h
struct ServerCreateGuidedInfo;             // CreateInfo.h
struct ServerCreateLootRequest;            // CreateInfo.h
struct ServerCreateProjectileInfo;         // CreateInfo.h
struct ServerLandInfo;                     // IClientArgs.h
struct ServerLaunchInfo;                   // IClientArgs.h
struct ServerMissionObjectiveStateInfo;    // IClientArgs.h
struct ServerReplaceMissionObjectiveInfo;  // IClientArgs.h
struct ServerRequestSpaceScriptInfo;       // IClientArgs.h
struct ServerSetGroupFeelingsInfo;         // IClientArgs.h
struct ServerSetMissionObjectivesInfo;     // IClientArgs.h
struct ServerSetReputationInfo;            // IClientArgs.h
struct ServerSystemSwitchOutInfo;          // IClientArgs.h
struct ActivateCruiseInfo;                     // IServerTypes.h
struct ActivateEquipInfo;                      // IServerTypes.h
struct ActivateThrustersInfo;                  // IServerTypes.h
struct FireWeaponInfo;                     // IServerTypes.h
struct GoTradelaneInfo;                        // IServerTypes.h
struct JettisonCargoInfo;                      // IServerTypes.h
struct SetTargetInfo;                          // IServerTypes.h
struct TractorObjectsInfo;                     // IServerTypes.h
// IClientArgs.h:
struct PayloadServerAdjustAttitude;
struct PayloadServerCfgInterfaceNotification;
struct PayloadServerSetCamera;
struct ServerDestroyObjectInfo;
struct ServerRepairObjectInfo;

// ============================================================================
// Export macros for rpclocal.dll (src/include/RPC/IServerImpl.h uses both).
//
// RPC_ICLIENT_API -- IClient is exported, never imported. The original rpclocal.dll,
// Server.dll and freelancer.exe each export their own ctor, copy ctor, operator= and vftable,
// and no module imports any of them.
// So the macro is dllexport in those modules (and RemoteClient) and plain everywhere else
// (Common.dll reaches this header through StarSystem.h / BaseDB.h). Never
// dllimport: each module defines its own copies of the special members
// (src/Network/RPCLocal/LocalClientProxy.cpp, src/Game/Server/IServerImpl.cpp,
// src/Freelancer/Client/Core/ClientExports.cpp). The vftable is exported from the TU whose
// constructor stamps it.
//
// RPCLOCAL_API -- rpclocal's own exports (IServerImpl, g_Client, g_Server, Get*Interface).
// IServerImpl.h declares the proxy used by rpclocal and RemoteServer. RemoteClient
// uses Server.dll's canonical IServerImpl.h instead. Import-library linkage
// and dynamic Get*Interface lookup are separate from this proxy export macro.
// ============================================================================
#if defined(RPCLOCAL_EXPORTS) || defined(SERVER_EXPORTS) || defined(FREELANCER_EXPORTS) || defined(REMOTECLIENT_EXPORTS)
#define RPC_ICLIENT_API __declspec(dllexport)
#else
#define RPC_ICLIENT_API
#endif

#ifdef RPCLOCAL_EXPORTS
#define RPCLOCAL_API __declspec(dllexport)
#else
#define RPCLOCAL_API __declspec(dllimport)
#endif

// ============================================================================
// IClient - 126 methods
// ============================================================================
class RPC_ICLIENT_API IClient {
public:
    // Exported by retail. User-declared (so no move members are generated and exported) and
    // defined once per module that links IClient (see RPC_ICLIENT_API); all trivial.
    IClient();
    IClient(const IClient& other);
    IClient& operator=(const IClient& other);

    // ---- the channel 1 mirror of the first nine IServer methods (the same *Info records)

    // FLPACKET_COMMON_FIREWEAPON (channel 1, opcode 0x02)
    virtual void SendCommonFireWeapon(unsigned int clientID, const FireWeaponInfo& info) = 0;
    // FLPACKET_COMMON_ACTIVATEEQUIP (channel 1, opcode 0x08)
virtual void SendCommonActivateEquip(unsigned int clientID, const ActivateEquipInfo& info) = 0;
    // FLPACKET_COMMON_ACTIVATECRUISE (channel 1, opcode 0x0e)
virtual void SendCommonActivateCruise(unsigned int clientID, const ActivateCruiseInfo& info) = 0;
    // FLPACKET_COMMON_ACTIVATETHRUSTERS (channel 1, opcode 0x15)
virtual void SendCommonActivateThrusters(unsigned int clientID, const ActivateThrustersInfo& info) = 0;
    // FLPACKET_COMMON_SETTARGET (channel 1, opcode 0x04)
virtual void SendCommonSetTarget(unsigned int clientID, const SetTargetInfo& info) = 0;
    // FLPACKET_COMMON_TRACTOROBJECTS (channel 1, opcode 0x1d)
virtual void SendCommonTractorObjects(unsigned int clientID, const TractorObjectsInfo& info) = 0;
    // FLPACKET_COMMON_GOTRADELANE (channel 1, opcode 0x0f)
virtual void SendCommonGoTradeLane(unsigned int clientID, const GoTradelaneInfo& info) = 0;
    // FLPACKET_COMMON_STOPTRADELANE (channel 1, opcode 0x10)
    // The sender serializes only shipID; the two ring ids are what IServer::StopTradelane
    // sends the other way and what freelancer.exe's receiver reads (it ignores the third), so
    // they keep the IServer meaning.
    virtual void SendCommonStopTradeLane(unsigned int clientID, unsigned int shipID,
                                         unsigned int tradelaneRing1, unsigned int tradelaneRing2) = 0;
    // FLPACKET_COMMON_JETTISONCARGO (channel 1, opcode 0x14)
virtual void SendCommonJettisonCargo(unsigned int clientID, const JettisonCargoInfo& info) = 0;

    // ---- non-senders

    // The one outbound path every sender ends in. rpclocal hands the packet to its
    // CDAConnection and does not read the id. RemoteClient.dll sends it with
    // CDPClientProxy::Send to the proxy of clientID, or calls CDPClientProxy::Disconnect when
    // packet is null; Server.dll sends a null packet on purpose. Named after its mirror
    // IServerImpl::PushToServer.
    virtual void PushToClient(unsigned int clientID, CDAPacket* packet) = 0;
    // rpclocal: loads the module whose path IServerImpl::Startup saved, takes its
    // GetClientInterface / GetChatClientInterface, forwards both of its own arguments to the
    // real IClient's Startup, then builds the packet factory.
    // RemoteClient.dll: CDPServer ctor, BeginHosting(port), SetMaxPlayers.
    // Server.dll passes both from SStartupInfo.
    virtual bool Startup(unsigned int maxPlayers, unsigned int port) = 0;
    // In rpclocal a stub that does nothing. The same code backs three exported rpclocal
    // names: IServerImpl::GetServerStats (not virtual), IServerImpl::OnConnect and
    // IServerImpl::SetActiveConnection; the IClient role is IServer::OnConnect's, hence the
    // name. Incoming FLPACKET_SERVER_CONNECTRESPONSE (channel 2, opcode 0x01) is delivered to
    // this method by IServerImpl::HandlePacket; freelancer.exe forwards the id to
    // CLoginMgr::OnConnectResponse.
    virtual void OnConnect(unsigned int clientID) = 0;

    // FLPACKET_SERVER_LOGINRESPONSE (channel 2, opcode 0x02)
    // The status byte is read through the argument; Server.dll passes &PlayerDB::Login's
    // result (an unsigned char).
    virtual void SendServerLoginResponse(unsigned int clientID, const unsigned char& status) = 0;
    // FLPACKET_SERVER_CHARACTERINFO (channel 2, opcode 0x03)
virtual void SendServerCharacterInfo(unsigned int clientID, const CharacterSet& characters) = 0;
    // FLPACKET_SERVER_CHARSELECTVERIFIED (channel 2, opcode 0x08)
virtual void SendServerCharSelectVerified(unsigned int clientID, const ServerCharSelectVerifiedInfo& info) = 0;

    // rpclocal: the real client's Shutdown, then frees that module and clears the cached
    // interface pointers. Mirrors IServerImpl::Shutdown.
    virtual void Shutdown() = 0;
    // Client-side pump. rpclocal creates the CDAConnection, emits
    // FLPACKET_SERVER_CONNECTRESPONSE once, then drains the client-to-server queue;
    // IServerImpl::Update calls it on Client. RemoteClient.dll's is CDPServer::DispatchMsgs.
    // Mirrors IServerImpl::Update. Returns 1 on every path, in rpclocal and in freelancer.exe's
    // own implementation; both known callers discard it.
    virtual int Update() = 0;
    // rpclocal: clears the connection-established flags, the id unread. RemoteClient.dll:
    // CDPClientProxy::Disconnect on clientID's proxy.
    virtual void DisconnectClient(unsigned int clientID) = 0;
    // rpclocal: always 0. RemoteClient.dll: CDPClientProxy::GetSendQSize for a clientID in
    // 1..0x80, else 0.
    virtual unsigned int GetSendQSize(unsigned int clientID) = 0;
    // rpclocal: the same code as GetSendQSize. RemoteClient.dll: CDPClientProxy::GetSendQBytes.
    virtual unsigned int GetSendQBytes(unsigned int clientID) = 0;
    // rpclocal: always 0.0. RemoteClient.dll: CDPClientProxy::GetLinkSaturation, else 0.0.
    virtual double GetLinkSaturation(unsigned int clientID) = 0;

    // ---- channel 2: player state

    // FLPACKET_SERVER_SETSHIPARCH (channel 2, opcode 0x23)
virtual void SendServerSetShipArch(unsigned int clientID, unsigned int shipArchID) = 0;
    // FLPACKET_SERVER_SETHULLSTATUS (channel 2, opcode 0x49)
    virtual void SendServerSetHullStatus(unsigned int clientID, float hullStatus) = 0;
    // FLPACKET_SERVER_SETCOLLISIONGROUPS (channel 2, opcode 0x48)
    // Server.dll passes the player's collision group list from PlayerData; rpclocal's receiver
    // passes the list inside the packet; freelancer.exe assigns it to its own collision group
    // list. Nobody tests it for null. The mirror of IServerImpl::ReqCollisionGroups (a
    // reference).
    virtual void SendServerSetCollisionGroups(unsigned int clientID, const std::list<CollisionGroupDesc>& groups) = 0;
    // FLPACKET_SERVER_SETEQUIPMENT (channel 2, opcode 0x24)
virtual void SendServerSetEquipment(unsigned int clientID, const EquipDescVector& equipment) = 0;
    // FLPACKET_SERVER_SETCARGO (channel 2, opcode 0x25)
virtual void SendServerSetCargo(unsigned int clientID, const EquipDescVector& cargo) = 0;
    // FLPACKET_SERVER_SETADDITEM (channel 2, opcode 0x2e)
    // addResult is EquipDescList::AddEquipmentItem's return (1 = folded into an existing
    // item, 0 = appended), sent as a dword.
    virtual void SendServerSetAddItem(unsigned int clientID, int addResult, const EquipDesc& item) = 0;
    // FLPACKET_SERVER_SETREMOVEITEM (channel 2, opcode 0x2f)
    // removeResult is EquipDescList::RemoveEquipmentItem's (-1 / 0 / 1); itemID is read as a
    // word.
    virtual void SendServerSetRemoveItem(unsigned int clientID, int removeResult, unsigned short itemID, int count) = 0;

    // ---- channel 2: the GF (base / room) mirror

    // FLPACKET_SERVER_SETSTARTROOM (channel 2, opcode 0x0d)
virtual void SendServerSetStartRoom(unsigned int clientID, unsigned int baseID, unsigned int roomID) = 0;
    // FLPACKET_SERVER_GFDESTROYCHARACTER (channel 2, opcode 0x15)
virtual void SendServerGFDestroyCharacter(unsigned int clientID, unsigned int roomID, unsigned int key) = 0;
    // FLPACKET_SERVER_GFUPDATECHAR (channel 2, opcode 0x26)
    // data/size: a MarshalBuffer image (CharacterProperties) that the packet copies.
    virtual void SendServerGFUpdateChar(unsigned int clientID, const unsigned char* data, unsigned int size) = 0;
    // FLPACKET_SERVER_GFCOMPLETECHARLIST (channel 2, opcode 0x0f)
virtual void SendServerGFCompleteCharList(unsigned int clientID, unsigned int roomID) = 0;
    // FLPACKET_SERVER_GFSCRIPTBEHAVIOR (channel 2, opcode 0x1a)
    // data/size: a MarshalBuffer image (ScriptBehavior) that the packet copies.
    virtual void SendServerGFScriptBehavior(unsigned int clientID, const unsigned char* data, unsigned int size) = 0;
    // FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR (channel 2, opcode 0x17)
virtual void SendServerGFDestroyScriptBehavior(unsigned int clientID, unsigned int roomID, unsigned int behaviorID) = 0;
    // FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST (channel 2, opcode 0x11)
virtual void SendServerGFCompleteScriptBehaviorList(unsigned int clientID, unsigned int roomID) = 0;
    // FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT (channel 2, opcode 0x1f)
    // data/size: a MarshalBuffer image (AmbientScriptProperties) that the packet copies.
    virtual void SendServerGFUpdateAmbientScript(unsigned int clientID, const unsigned char* data, unsigned int size) = 0;
    // FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT (channel 2, opcode 0x19)
virtual void SendServerGFDestroyAmbientScript(unsigned int clientID, unsigned int roomID, unsigned int key) = 0;
    // FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST (channel 2, opcode 0x13)
virtual void SendServerGFCompleteAmbientScriptList(unsigned int clientID, unsigned int roomID) = 0;
    // FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER (channel 2, opcode 0x16)
virtual void SendServerGFDestroyMissionComputer(unsigned int clientID, unsigned int baseID, unsigned int key) = 0;
    // FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER (channel 2, opcode 0x1d)
    // data/size: a MarshalBuffer image (MissionVendorProperties) that the packet copies.
    virtual void SendServerGFUpdateMissionComputer(unsigned int clientID, const unsigned char* data, unsigned int size) = 0;
    // FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST (channel 2, opcode 0x10)
virtual void SendServerGFCompleteMissionComputerList(unsigned int clientID, unsigned int baseID) = 0;
    // FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE (channel 2, opcode 0x20)
    // data/size: a MarshalBuffer image (MissionVendorAcceptance) that the packet copies.
    virtual void SendServerGFMissionVendorAcceptance(unsigned int clientID, const unsigned char* data, unsigned int size) = 0;
    // FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY (channel 2, opcode 0x5a)
    // reason is pub::GF::ReportWhyMissionVendorEmpty's MVEmptyReason (Pub.h), which
    // has no fixed underlying type and so cannot be forward-declared here; the sender keeps
    // its low byte.
    virtual void SendServerGFMissionVendorWhyEmpty(unsigned int clientID, unsigned int reason) = 0;
    // FLPACKET_SERVER_GFDESTROYNEWSBROADCAST (channel 2, opcode 0x14)
virtual void SendServerGFDestroyNewsBroadcast(unsigned int clientID, unsigned int baseID, unsigned int key) = 0;
    // FLPACKET_SERVER_GFUPDATENEWSBROADCAST (channel 2, opcode 0x1e)
    // data/size: a MarshalBuffer image (NewsBroadcastProperties) that the packet copies.
    virtual void SendServerGFUpdateNewsBroadcast(unsigned int clientID, const unsigned char* data, unsigned int size) = 0;
    // FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST (channel 2, opcode 0x0e)
virtual void SendServerGFCompleteNewsBroadcastList(unsigned int clientID, unsigned int baseID) = 0;

    // ---- channel 2: space objects

    // FLPACKET_SERVER_CREATESOLAR (channel 2, opcode 0x42)
virtual void SendServerCreateSolar(unsigned int clientID, const CSolarCreateInfo& info) = 0;
    // FLPACKET_SERVER_CREATESHIP (channel 2, opcode 0x04)
virtual void SendServerCreateShip(unsigned int clientID, const CShipCreateInfo& info) = 0;
    // FLPACKET_SERVER_CREATELOOT (channel 2, opcode 0x28)
virtual void SendServerCreateLoot(unsigned int clientID, const ServerCreateLootRequest& info) = 0;
    // FLPACKET_SERVER_CREATEMINE (channel 2, opcode 0x2c)
virtual void SendServerCreateMine(unsigned int clientID, const ServerCreateProjectileInfo& info) = 0;
    // FLPACKET_SERVER_CREATEGUIDED (channel 2, opcode 0x37)
virtual void SendServerCreateGuided(const unsigned int& clientID, const ServerCreateGuidedInfo& info) = 0;
    // FLPACKET_SERVER_CREATECOUNTER (channel 2, opcode 0x2d)
    // clientID by reference.
    virtual void SendServerCreateCounter(const unsigned int& clientID, const ServerCreateProjectileInfo& info) = 0;
    // FLPACKET_SERVER_EXPLODEASTEROIDMINE (channel 2, opcode 0x31)
virtual void SendServerExplodeAsteroidMine(unsigned int clientID, const MineExplosion& info) = 0;
    // FLPACKET_SERVER_SETGUIDEDTARGET (channel 2, opcode 0x4a)
    // The widths are the original's (dword, dword, word); the names are from the packet name
    // only: no port caller, and freelancer.exe's receiver does nothing.
    virtual void SendServerSetGuidedTarget(unsigned int clientID, unsigned int guidedID, unsigned int targetID,
                                           unsigned short targetSubObjID) = 0;
    // FLPACKET_COMMON_UPDATEOBJECT (channel 1, opcode 0x01)
virtual void SendCommonUpdateObject(unsigned int clientID, const CommonUpdateObjectInfo& info) = 0;
    // FLPACKET_SERVER_DESTROYOBJECT (channel 2, opcode 0x06)
virtual void SendServerDestroyObject(unsigned int clientID, const ServerDestroyObjectInfo& info) = 0;
    // FLPACKET_SERVER_ACTIVATEOBJECT (channel 2, opcode 0x0a)
virtual void SendServerActivateObject(unsigned int clientID, const PayloadServerActivateObject& info) = 0;
    // FLPACKET_SERVER_SYSTEM_SWITCH_OUT (channel 2, opcode 0x21)
virtual void SendServerSystemSwitchOut(unsigned int clientID, const ServerSystemSwitchOutInfo& info) = 0;
    // FLPACKET_SERVER_SYSTEM_SWITCH_IN (channel 2, opcode 0x22)
virtual void SendServerSystemSwitchIn(unsigned int clientID, const PayloadServerSystemSwitchIn& info) = 0;
    // FLPACKET_SERVER_LAND (channel 2, opcode 0x0b)
virtual void SendServerLand(unsigned int clientID, const ServerLandInfo& info) = 0;
    // FLPACKET_SERVER_LAUNCH (channel 2, opcode 0x07)
virtual void SendServerLaunch(unsigned int clientID, const ServerLaunchInfo& info) = 0;
    // FLPACKET_SERVER_REQUESTCREATESHIPRESP (channel 2, opcode 0x27)
    // success is sent as a byte (Server.dll's IServerImpl::RequestCreateShip computes it as a
    // bool); shipID is the new ship's id.
    virtual void SendServerRequestCreateShipResp(unsigned int clientID, bool success, unsigned int shipID) = 0;
    // FLPACKET_SERVER_REQUESTSPACESCRIPT (channel 2, opcode 0x32)
virtual void SendServerRequestSpaceScript(unsigned int clientID, const ServerRequestSpaceScriptInfo& info) = 0;
    // FLPACKET_SERVER_DAMAGEOBJECT (channel 2, opcode 0x05)
    // damage is copied into the packet's DamageList.
    virtual void SendServerDamageObject(unsigned int clientID, unsigned int objectID, const DamageList& damage) = 0;
    // FLPACKET_SERVER_ITEMTRACTORED (channel 2, opcode 0x38)
virtual void SendServerItemTractored(unsigned int clientID, const PayloadServerItemTractored& info) = 0;
    // FLPACKET_SERVER_USE_ITEM (channel 2, opcode 0x51)
virtual void SendServerUseItem(unsigned int clientID, const PayloadServerUseItem& info) = 0;
    // FLPACKET_SERVER_SETREPUTATION (channel 2, opcode 0x29)
virtual void SendServerSetReputation(unsigned int clientID, const ServerSetReputationInfo& info) = 0;
    // FLPACKET_SERVER_ADJUSTATTITUDE (channel 2, opcode 0x2a)
    // info is read as a dword and a float.
    virtual void SendServerAdjustAttitude(unsigned int clientID, const PayloadServerAdjustAttitude& info) = 0;
    // FLPACKET_SERVER_SENDCOMM (channel 2, opcode 0x4f)
    // commCostume is a Costume BY VALUE (13 dwords); textIDs is an array of textCount dwords
    // (count compared signed); duration is a float; the last argument is stored as a byte and
    // rpclocal's receiver always passes 0 for it. captionIDs is the caption's name line (the
    // client's comm Appearance), permutationIDs the IDS of the text-order string ("0, 1, 2",
    // resources.dll 19001..19011).
    virtual void SendServerSendComm(unsigned int clientID, unsigned int senderID, unsigned int receiverID,
                                    unsigned int voiceID, Costume commCostume, unsigned int captionIDs,
                                    const unsigned int* textIDs, int textCount, unsigned int permutationIDs,
                                    float duration, bool receiverIsOwnShip) = 0;
    // FLPACKET_SERVER_SENDNNMESSAGE (channel 2, opcode 0x56)
virtual void SendServerSendNNMessage(unsigned int clientID, unsigned int messageID) = 0;

    // ---- channel 2: missions (clientID by reference -- the senders dereference it)

    // FLPACKET_SERVER_SET_MISSION_MESSAGE (channel 2, opcode 0x45)
virtual void SendServerSetMissionMessage(const unsigned int& clientID, const SetMissionMessageInfo& message) = 0;
    // FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE (channel 2, opcode 0x34)
virtual void SendServerReplaceMissionObjective(const unsigned int& clientID,
                                                   const ServerReplaceMissionObjectiveInfo& info) = 0;
    // FLPACKET_SERVER_SETMISSIONOBJECTIVES (channel 2, opcode 0x35)
virtual void SendServerSetMissionObjectives(const unsigned int& clientID,
                                                const ServerSetMissionObjectivesInfo& info) = 0;
    // FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE (channel 2, opcode 0x33)
virtual void SendServerSetMissionObjectiveState(const unsigned int& clientID,
                                                    const ServerMissionObjectiveStateInfo& info) = 0;
    // FLPACKET_SERVER_MISSIONSAVEA (channel 2, opcode 0x5b)
    // clientID BY VALUE here. freelancer.exe's receiver passes both arguments on to
    // IServer::MissionSaveB, whose missionID is an unsigned long.
    virtual void SendServerMissionSaveA(unsigned int clientID, unsigned long missionID) = 0;
    // FLPACKET_SERVER_MARKOBJ (channel 2, opcode 0x46)
    // markType is pub::Player::MarkObj's int; the sender keeps its low byte.
    virtual void SendServerMarkObj(const unsigned int& clientID, unsigned int objectID, int markType) = 0;
    // FLPACKET_SERVER_CFGINTERFACENOTIFICATION (channel 2, opcode 0x47)
virtual void SendServerCfgInterfaceNotification(const unsigned int& clientID,
                                                    const PayloadServerCfgInterfaceNotification& info) = 0;

    // ---- channel 2: player statistics (clientID by reference)

    // FLPACKET_SERVER_SETCASH (channel 2, opcode 0x30)
virtual void SendServerSetCash(const unsigned int& clientID, int cash) = 0;
    // FLPACKET_SERVER_SETNUMKILLS (channel 2, opcode 0x3e)
virtual void SendServerSetNumKills(const unsigned int& clientID, int numKills) = 0;
    // FLPACKET_SERVER_SETMISSIONSUCCESSES (channel 2, opcode 0x3f)
virtual void SendServerSetMissionSuccesses(const unsigned int& clientID, int numSuccesses) = 0;
    // FLPACKET_SERVER_SETMISSIONFAILURES (channel 2, opcode 0x40)
virtual void SendServerSetMissionFailures(const unsigned int& clientID, int numFailures) = 0;
    // FLPACKET_SERVER_LOADHINT (channel 2, opcode 0x4d)
    // Not const: the sender calls the hint's own Serialize and CleanUp virtuals on it. A
    // pointer: both receivers (rpclocal and remoteserver) pass null for any wire Kind but 1.
    // No implementer null-tests it; freelancer.exe's receiver reads Kind first.
    virtual void SendServerLoadHint(const unsigned int& clientID, CBaseHint* hint) = 0;
    // FLPACKET_SERVER_SETGROUPFEELINGS (channel 2, opcode 0x2b)
virtual void SendServerSetGroupFeelings(unsigned int clientID, const ServerSetGroupFeelingsInfo& info) = 0;
    // FLPACKET_SERVER_REQUEST_RETURNED (channel 2, opcode 0x44)
    // The sender keeps one byte of each of the last three; both ends treat them as ints
    // (Server.dll's RequestReturned(int, int, int) and freelancer.exe's receiver).
    virtual void SendServerRequestReturned(const unsigned int& clientID, unsigned int shipID, int requestType,
                                           int response, int extra) = 0;
    // FLPACKET_SERVER_REPAIROBJECT (channel 2, opcode 0x3c)
virtual void SendServerRepairObject(unsigned int clientID, const ServerRepairObjectInfo& info) = 0;
    // FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE (channel 2, opcode 0x3d)
    // flag: one byte; Server.dll passes 1 and freelancer.exe never reads it. Its meaning is not
    // known.
    virtual void SendServerRemoteObjectCargoUpdate(const unsigned int& clientID, unsigned int objectID,
                                                   const EquipDescVector& cargo, unsigned char flag) = 0;
    // FLPACKET_SERVER_OBJECTCARGOUPDATE (channel 2, opcode 0x55)
virtual void SendServerObjectCargoUpdate(const unsigned int& clientID, unsigned int objectID,
                                             const EquipDesc& item) = 0;
    // FLPACKET_SERVER_BURNFUSE (channel 2, opcode 0x41)
virtual void SendServerBurnFuse(const unsigned int& clientID, const ServerBurnFuseInfo& info) = 0;
    // FLPACKET_SERVER_SET_CAMERA (channel 2, opcode 0x4b)
virtual void SendServerSetCamera(const unsigned int& clientID, const PayloadServerSetCamera& info) = 0;
    // FLPACKET_SERVER_REVERT_CAMERA (channel 2, opcode 0x4c)
virtual void SendServerRevertCamera(const unsigned int& clientID) = 0;
    // FLPACKET_SERVER_SET_STORY_CUE (channel 2, opcode 0x43)
    // Both by reference: the sender dereferences the cue as well as clientID;
    // pub::Player::SetStoryCue passes &cue.
    virtual void SendServerSetStoryCue(const unsigned int& clientID, const unsigned int& cueID) = 0;

    // ---- channel 1: the byte-block family (see PayloadCommonBuffer)

    // FLPACKET_COMMON_SET_WEAPON_GROUP (channel 1, opcode 0x11)
    // BORROWS data: stored with the ownership byte left 0.
    virtual void SendCommonSetWeaponGroup(unsigned int clientID, const unsigned char* data, unsigned int size) = 0;
    // FLPACKET_COMMON_SET_VISITED_STATE (channel 1, opcode 0x13)
    // TAKES data over: the packet sets its ownership byte and frees it.
    virtual void SendCommonSetVisitedState(unsigned int clientID, unsigned char* data, unsigned int size) = 0;
    // FLPACKET_COMMON_REQUEST_BEST_PATH (channel 1, opcode 0x16)
    // COPIES data.
    virtual void SendCommonRequestBestPath(unsigned int clientID, const unsigned char* data, unsigned int size) = 0;
    // FLPACKET_COMMON_REQUEST_PLAYER_STATS (channel 1, opcode 0x18)
    // COPIES data, as SendCommonRequestBestPath.
    virtual void SendCommonRequestPlayerStats(unsigned int clientID, const unsigned char* data, unsigned int size) = 0;
    // FLPACKET_COMMON_POP_UP_DIALOG (channel 1, opcode 0x1b)
    // Both FmtStrs are flattened into the packet; buttons follows them as a dword.
    virtual void SendCommonPopUpDialog(unsigned int clientID, const FmtStr& title, const FmtStr& text,
                                       unsigned int buttons) = 0;
    // FLPACKET_COMMON_REQUEST_GROUP_POSITIONS (channel 1, opcode 0x17)
    // TAKES data over.
    virtual void SendCommonRequestGroupPositions(unsigned int clientID, unsigned char* data, unsigned int size) = 0;
    // FLPACKET_COMMON_SET_MISSION_LOG (channel 1, opcode 0x19)
    // TAKES data over.
    virtual void SendCommonSetMissionLog(unsigned int clientID, unsigned char* data, unsigned int size) = 0;
    // FLPACKET_COMMON_SET_INTERFACE_STATE (channel 1, opcode 0x1c)
    // TAKES data over.
    virtual void SendCommonSetInterfaceState(unsigned int clientID, unsigned char* data, unsigned int size) = 0;
    // FLPACKET_COMMON_REQUEST_RANK_LEVEL (channel 1, opcode 0x1a)
    // TAKES data over.
    virtual void SendCommonRequestRankLevel(unsigned int clientID, unsigned char* data, unsigned int size) = 0;

    // FLPACKET_SERVER_SETDIRECTIVE (channel 2, opcode 0x4e)
    // clientID by reference.
    virtual void SendServerSetDirective(const unsigned int& clientID, const PayloadServerSetDirective& info) = 0;

    // ---- FLPACKET_COMMON_PLAYER_TRADE (channel 1, opcode 0x12): eight senders, each writing
    //      its sub-type literal first in the payload; suffix = the IServerImpl method that
    //      writes the same literal.

    // sub-type 0x01 (IServerImpl::InitiateTrade)
virtual void SendCommonPlayerTradeInitiateTrade(unsigned int clientID, unsigned int shipID) = 0;
    // sub-type 0x02 (IServerImpl::TerminateTrade)
virtual void SendCommonPlayerTradeTerminateTrade(unsigned int clientID, int reason) = 0;
    // sub-type 0x40 (IServerImpl::AcceptTrade)
    // accepted is sent as a byte.
    virtual void SendCommonPlayerTradeAcceptTrade(unsigned int clientID, unsigned int shipID, bool accepted) = 0;
    // sub-type 0x04 (IServerImpl::SetTradeMoney)
virtual void SendCommonPlayerTradeSetTradeMoney(unsigned int clientID, unsigned int shipID, unsigned long money) = 0;
    // sub-type 0x08 (IServerImpl::AddTradeEquip)
virtual void SendCommonPlayerTradeAddTradeEquip(unsigned int clientID, unsigned int shipID, const EquipDesc& item) = 0;
    // sub-type 0x10 (IServerImpl::DelTradeEquip)
virtual void SendCommonPlayerTradeDelTradeEquip(unsigned int clientID, unsigned int shipID, const EquipDesc& item) = 0;
    // sub-type 0x20 (IServerImpl::RequestTrade)
virtual void SendCommonPlayerTradeRequestTrade(unsigned int clientID, unsigned int shipID) = 0;
    // sub-type 0x80 (IServerImpl::StopTradeRequest)
virtual void SendCommonPlayerTradeStopTradeRequest(unsigned int clientID, unsigned int shipID) = 0;

    // FLPACKET_SERVER_SCANNOTIFY (channel 2, opcode 0x39)
virtual void SendServerScanNotify(unsigned int clientID, unsigned int scannerID, unsigned int goodID) = 0;

    // ---- FLPACKET_SERVER_PLAYERLIST (channel 2, opcode 0x52): three senders, the kind
    //      dword first in the payload (1 add, 2 remove, 0 clear), then the name and the id.

    // kind 1
    // name is copied with _wcsdup after a null test; alreadyPresent is a byte: 1 when
    // Server.dll lists an existing player to a newcomer, 0 when it announces the newcomer
    // (freelancer.exe tests it for 0).
    virtual void SendServerPlayerListAdd(unsigned int clientID, const wchar_t* name, unsigned int playerID,
                                         bool alreadyPresent) = 0;
    // kind 2
    virtual void SendServerPlayerListRemove(unsigned int clientID, unsigned int playerID) = 0;
    // kind 0
    virtual void SendServerPlayerListClear(unsigned int clientID) = 0;

    // ---- FLPACKET_SERVER_MISCOBJUPDATE (channel 2, opcode 0x54): eight senders, each
    //      setting its own bits of the flag word that opens the payload (Payloads.h table).

    // flags 0x0009
    // freelancer.exe stores groupID in the CShip.
    virtual void SendServerMiscObjUpdateObjectGroup(unsigned int clientID, unsigned int objectID, unsigned int groupID) = 0;
    // flags 0x0002
    // Server.dll: PlayerData GroupMissionID / GroupMissionSetBy (pub::Player::SetMsnID).
    virtual void SendServerMiscObjUpdateMission(unsigned int clientID, unsigned int missionID, unsigned int missionSetBy) = 0;
    // flags 0x0010
    // The server's message of the day, by reference on every side: Server.dll passes
    // PlayerDB::m_Motd or the message of PlayerDB::SetMOTD; rpclocal's sender assigns it into
    // the packet without a test and its receiver passes the string inside the packet;
    // freelancer.exe reads the string's buffer (the empty string when it has none) and passes
    // it on as a wchar_t*. The client id is not read by freelancer.exe.
    virtual void SendServerMiscObjUpdateMotd(unsigned int clientID, const std::wstring& motd) = 0;
    // flags 0x0028
    virtual void SendServerMiscObjUpdateAffiliation(unsigned int clientID, unsigned int objectID,
                                                    unsigned int affiliation) = 0;
    // flags 0x0044
    // rank travels as a word; freelancer.exe compares playerID with its own clientID.
    virtual void SendServerMiscObjUpdateRank(unsigned int clientID, unsigned int playerID, int rank) = 0;
    // flags 0x0005
    virtual void SendServerMiscObjUpdatePlayerGroup(unsigned int clientID, unsigned int playerID, unsigned int groupID) = 0;
    // flags 0x0084
    virtual void SendServerMiscObjUpdateSystem(unsigned int clientID, unsigned int playerID, unsigned int systemID) = 0;
    // flags 0x0100
    // A vector of dwords by reference: Server.dll's UpdateFormationState passes a local
    // vector, rpclocal's sender writes it element by element and its receiver passes the
    // vector inside the packet; freelancer.exe reads its 4-byte elements from first to last.
    virtual void SendServerMiscObjUpdateFormation(unsigned int clientID, const std::vector<unsigned int>& memberIDs) = 0;

    // FLPACKET_SERVER_FORMATION_UPDATE (channel 2, opcode 0x53)
    // offset: three floats copied through the reference, a Vector.
    virtual void SendServerFormationUpdate(unsigned int clientID, unsigned int leaderID, const Vector& offset) = 0;
    // FLPACKET_SERVER_SET_MUSIC (channel 2, opcode 0x57)
    // pub::Audio::SetMusic's Tryptich unpacked: four dwords, a byte and a float. The music
    // names follow freelancer.exe's StarSysSetMusicOverride; flag is Tryptich::PlayOnce (the
    // music plays once, not looping).
    virtual void SendServerSetMusic(unsigned int clientID, unsigned int spaceMusic, unsigned int dangerMusic,
                                    unsigned int battleMusic, unsigned int overrideMusic, bool flag,
                                    float fade) = 0;
    // FLPACKET_SERVER_CANCEL_MUSIC (channel 2, opcode 0x58)
virtual void SendServerCancelMusic(unsigned int clientID) = 0;
    // FLPACKET_SERVER_PLAY_SOUND_EFFECT (channel 2, opcode 0x59)
virtual void SendServerPlaySoundEffect(unsigned int clientID, unsigned int soundID) = 0;
    // Writes local packet statistics to the named CSV file (the mirror of
    // IServerImpl::DumpPacketStats).
    virtual void DumpPacketStats(const char* name) = 0;
};

// ============================================================================
// IChatClient - 1 method. rpclocal keeps it as a second base of the same object:
// GetChatClientInterface() returns the IChatClient part of Client.
// ============================================================================
class IChatClient {
public:
    // FLPACKET_COMMON_CHATMSG (channel 1, opcode 0x05)
    // targetID and senderID go into the packet whole; PushToClient gets targetID's low word,
    // the client id inside the ChatID. data is copied only when it and size are both
    // non-zero. The order is IChatServer::SubmitChat's: ChatID by value, the size an
    // unsigned long, the data `const void*`.
    virtual void SendCommonChatMsg(ChatID targetID, ChatID senderID, unsigned long size, const void* data) = 0;
};

// ============================================================================
// Exported by BOTH rpclocal.dll (ordinal 111) and freelancer.exe.
// ============================================================================
extern "C" {
#if !defined(REMOTESERVER_EXPORTS)
    __declspec(dllexport) IClient* GetClientInterface();  // ordinal 111
#endif
}
