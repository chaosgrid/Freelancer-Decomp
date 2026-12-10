// The non-space half of IServerImpl, the interface the network layer calls into the
// server: Startup, Shutdown, Update and ElapseTime, login and connection handling, character
// select, create and delete, base and location enter and exit, goods buy and sell, equipment
// and cash requests, and save game.
//
// The class is declared in IServerImpl.h; the in-space requests are in
// IServerS.cpp.
//
// Retail: Server.dll, class IServerImpl.

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Server/IServerImpl.h"
#include "Space/SrvGameObject.h"
#include "Common/DataConfig.h"
#include "Common/Timing.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/GoodList.h"
#include "Common/Universe.h"
#include "Server/PlayerData.h"
#include "Server/ISave.h"
#include "Server/CharacterSet.h"
#include "Common/CmnMisc.h"
#include "Server/Controller.h"
#include "Server/StarSystem.h"
#include "GF/BaseDB.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "DALib/DALib.h"
#include "ReadFile/ReadFile.h"
#include "Common/PhySys.h"
#include "Common/AsteroidSystem.h"
#include "Common/AnimDB.h"
#include "ServerInternal.h"
#include <windows.h>
#include <mmsystem.h>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <list>
#include <cstring>

#pragma comment(lib, "winmm.lib")

// IClient's default constructor, copy constructor and operator=, which rpclocal and
// Server.dll both export. The class is abstract and has no data, so all three are trivial.
IClient::IClient() {}
IClient::IClient(const IClient& other) { (void)other; }
IClient& IClient::operator=(const IClient& other) { (void)other; return *this; }

// Accessed by SendGroupID/SendSystemID in PlayerDB.cpp.
IClient* g_ClientInterface = nullptr;
// The IChatClient half of rpclocal's Client object; CPlayerGroup's group/chat senders
// call its single method (see PlayerGroup.cpp). Nothing writes it after Startup, so it
// outlives Shutdown with its stale value.
IChatClient* g_ChatClientInterface = nullptr;
// Variables local to this file.
namespace
{
    // The server clock is two doubles plus this Delta; the server time is
    // g_ElapsedTimeAccum + g_ServerTimeBase. g_ElapsedTimeAccum is the running sum
    // ElapseTime adds ReadDt() into, never reset; g_ServerTimeBase is the base a loaded game
    // or world file sets (Server_LoadSinglePlayerState, Server_LoadWorldState) and Startup
    // zeroes.
    Timing::Delta g_TimingDelta;
} // namespace
double g_ElapsedTimeAccum = 0.0;
double g_ServerTimeBase = 0.0;

// Server_SaveSinglePlayerState -- the writer half of Server_LoadSinglePlayerState (below);
// only called by PlayerData::SerializeToFile, in single player. The clock sum is narrowed
// to float.
// Retail: 0x06d447c0
void Server_SaveSinglePlayerState(ISave* writer) {
    writer->WriteSection("Time");
    writer->WriteFloat("seconds", (float)(g_ElapsedTimeAccum + g_ServerTimeBase));
    ::Reputation::Save(writer);
    Server_ControllerDispatch(0, pub::Controller::Message::SAVE_GAME, writer->GetFile());
}

// Server_LoadSinglePlayerState -- called only by the CharacterSelect worker
// (PlayerData::LoadSelectedCharacter) in single player, on the reader it opened over the
// selected character file. The ReadValue result is ignored.
// Retail: 0x06d44810
void Server_LoadSinglePlayerState(INIReader& reader) {
    INIReader::State saved;
    reader.GetState(saved);
    double time = 0.0;
    if (reader.ReadHeader()) {
        do {
            if (!reader.IsHeader("Time"))
                continue;
            reader.ReadValue();
            time = reader.GetValueFloat(0);
            break;
        } while (reader.ReadHeader());
    }
    reader.SetState(saved);
    g_ServerTimeBase = time;
    g_TimingDelta.Start();
    ::Reputation::FreeFeelings();
    ::Reputation::LoadFeelings(reader);
    Server_ControllerDispatch(0, pub::Controller::Message::LOAD_GAME, &reader);
}

// The counter block GetServerStats copies out. Startup zero-fills it; Login bumps
// LoginSuccessCount / LoginFailCount, PlayerDB::Logout LogoutCount (PlayerDB.cpp),
// AbortMission AbortMissionCount, EqObj's destroy PlayerDeathCount.
ServerStats g_ServerStats = {};
// [Freelancer] initial_world. Read also by PlayerDB::CreateRestartFile, hence external
// linkage.
char g_InitialWorldPath[260] = {0};

// Helpers local to this file.
namespace
{
    void Server_ReadWorldINI(const char* configPath);
    void Server_LoadWorldState();
} // namespace

// IServerImpl and the exported object g_Server are declared in
// src/include/Server/IServerImpl.h; g_Server is defined at the end of this file.

// Retail writes no boot diagnostics here.
// Retail: 0x06d44b70
bool IServerImpl::Startup(const StartupInfo& info) {
    g_ServerTimeBase = 0.0;             // the base only; g_ElapsedTimeAccum is not reset
    g_TimingDelta.Start();
    srand(timeGetTime());
    RefreshLoadingProgress();
    if (CreateID("Freelancer") == 0)
        return false;
    g_Players.Init(info.MaxPlayers, info.AllowNewPlayers != 0);
    RefreshLoadingProgress();
    // The module path; the INI path goes to DataConfig below.
    Server_LoadClientDll(info.ModulePath);
    g_ClientInterface = Server_GetLoadedClientInterface();
    g_ChatClientInterface = Server_GetLoadedChatClientInterface();
    RefreshLoadingProgress();
    memset(&g_ServerStats, 0, sizeof(g_ServerStats));
    // DataConfig::Startup returns 0 on success (DataConfig.cpp keeps that
    // convention); a failure skips the whole init block and is what Startup returns.
    // DataConfig::Startup and Server_ReadWorldINI take the INI path.
    const bool configOk = (DataConfig::Startup(info.INIPath, nullptr, nullptr) == 0);
    if (configOk) {
        Server_ReadWorldINI(info.INIPath);
        Server_LoadInitialDlls(info.INIPath);
        RefreshLoadingProgress();
        // Multiplayer only.
        if (!SinglePlayer())
            Server_LoadWorldState();
        RefreshLoadingProgress();
        Server_SubsystemInit();
        RefreshLoadingProgress();
        Server_PlayerSubsystemInit(info.MaxPlayers, info.AllowPvp);
        RefreshLoadingProgress();
    }
    // Session init, reached on both paths and called with no null test.
    g_ClientInterface->Startup(info.MaxPlayers, info.Port);
    RefreshLoadingProgress();
    return configOk;
}

void IServerImpl::Shutdown() {
    g_Players.LogoutAll();
    Server_CleanupPhysics();
    CObject::ShrinkHeaps();
    Server_SubsystemShutdown();
    Server_ControllerCleanup();
    DataConfig::Shutdown();
    if (g_ClientInterface) { // the original tests it here too
        // Tears the real client interface down.
        g_ClientInterface->Shutdown();
        Server_FreeClientDll();
        g_ClientInterface = nullptr;
    }
    g_Players.Free();
}

int IServerImpl::Update() {
    // The client-side pump, with no null test.
    g_ClientInterface->Update();
    return 1;
}

void IServerImpl::ElapseTime(float dt) {
    double realDt = g_TimingDelta.ReadDt();
    if (realDt < 0.0) realDt = 0.0;
    g_ElapsedTimeAccum += realDt;
    Server_PhysicsUpdate(dt);
    Server_SubsystemUpdate(dt);                // given the dt argument
    Server_TimerTick(dt);
    Server_TimerFiring(dt);
}

// A no-op.
// Retail: 0x06ce1050
void IServerImpl::SetActiveConnection(FLConnection /*conn*/) {}
// Returns true.
// Retail: 0x06d519e0
bool IServerImpl::SwapConnections(FLConnection /*conn_a*/, FLConnection /*conn_b*/) { return true; }
void IServerImpl::Connect(const char* serverName, unsigned short* password) {}

// IServerImpl::DisConnect -- only the masked ids are tested; the second call of each pair
// re-reads the id. `type` is ignored, as in the original.
// Retail: 0x06d44fd0
void IServerImpl::DisConnect(unsigned int sessionID, FLConnection type) {
    (void)type;
    if (!g_Players.IsValid(sessionID)) return;
    // Calls through the global object rather than `this`, as in the original.
    if ((g_Players[sessionID].CurrentLocation & FLIDMaker::ID_VALUE_MASK) != 0) {
        g_Server.LocationInfoRequest(g_Players[sessionID].CurrentLocation, sessionID, false);
        g_Server.LocationExit(g_Players[sessionID].CurrentLocation, sessionID);
    }
    if ((g_Players[sessionID].CurrentBase & FLIDMaker::ID_VALUE_MASK) != 0) {
        g_Server.BaseInfoRequest(g_Players[sessionID].CurrentBase, sessionID, false);
        g_Server.BaseExit(g_Players[sessionID].CurrentBase, sessionID);
    }
    g_Players.Logout(sessionID);
}

// IServerImpl::OnConnect -- sends the message of the day to the new session, with no null
// test on the interface. PlayerDB::SetMOTD sends the same to every connected session.
// Retail: 0x06d45090
void IServerImpl::OnConnect(unsigned int sessionID) {
    g_ClientInterface->SendServerMiscObjUpdateMotd(sessionID, g_Players.GetMOTD());
}

void IServerImpl::Login(const LoginInfo& info, unsigned int sessionID) {
    // Outside single player, a slot that already has a client (ClientID set) is a
    // duplicate login and is dropped.
    bool isSP = SinglePlayer();
    if (!isSP) {
        PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
        if (player && player->ClientID != 0) return;
    }
    unsigned char result = g_Players.Login(info, sessionID);
    if (result == LOGIN_ACCEPTED) Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGIN, &sessionID);
    // FLPACKET_SERVER_LOGINRESPONSE; the status byte travels by reference.
    g_ClientInterface->SendServerLoginResponse(sessionID, result);
    // Retail reads back the stored login result here
    // before the statistics are counted.
    if (result == LOGIN_ACCEPTED) {
        g_ServerStats.LoginSuccessCount++;
    } else {
        g_ServerStats.LoginFailCount++;
    }
}

void IServerImpl::CharacterInfoReq(unsigned int sessionID, bool sendEmpty) {
    if (!g_Players.IsValid(sessionID)) return;

    CharacterSet set;

    // Only when the bool is false does the slot fill it (PlayerData::BuildCharacterSet);
    // with the bool set (CreateNewCharacter's failure path), the list goes out empty.
    if (!sendEmpty)
        g_Players[sessionID].BuildCharacterSet(set);

    // FLPACKET_SERVER_CHARACTERINFO; no null test on the interface.
    g_ClientInterface->SendServerCharacterInfo(sessionID, set);
}

void IServerImpl::CharacterSelect(const CharacterID& charID, unsigned int sessionID) {
    if (!g_Players.IsValid(sessionID)) return;
    PlayerData& slot = g_Players[sessionID];

    // The worker PlayerData::SelectCharacter; a miss or a failed load ends here.
    if (!slot.SelectCharacter(charID, sessionID)) return;

    // The SETREPUTATION argument. The original leaves Attitude unset; here it starts at
    // zero.
    ServerSetReputationInfo info;
    info.Attitude = 0.0f;
    info.Affiliation = 0;
    info.Rank = 0;
    info.Relations = nullptr;
    info.RelationCount = 0;
    info.Pad_0x15[0] = 0;
    info.Pad_0x15[1] = 0;
    info.Pad_0x15[2] = 0;
    info.DisplayName[0] = L'\0';
    info.VibeHandle = slot.RepVibe;
    info.Relations = static_cast< ::Reputation::Relation*>(
        ::operator new(::Reputation::GroupCount() * 8));
    wchar_t const* vibeName = nullptr;
    ::Reputation::Vibe::Get(info.VibeHandle, info.Affiliation, info.Rank,
                            info.RelationCount, info.Relations, info.NameA,
                            info.NameB, vibeName);
    if (vibeName == nullptr) {
        info.DisplayName[0] = L'\0';
    } else {
        wcscpy(info.DisplayName, vibeName);                          // unbounded, as retail
    }

    // To every active slot.
    for (PlayerData* active = g_Players.TraverseActive(nullptr); active != nullptr;
         active = g_Players.TraverseActive(active)) {
        g_ClientInterface->SendServerSetReputation(active->ClientID, info);
    }

    // Value-initialised: arrivalObjID and position are zero.
    pub::Controller::SystemEnterMessage enterEvent = pub::Controller::SystemEnterMessage();
    enterEvent.SystemID = slot.SystemID;
    enterEvent.OtherSystemID = 0;
    enterEvent.PlayerID = sessionID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_ENTER, &enterEvent);

    // The original leaves Unused_0x04 unset; here it is zero. The time is the server clock
    // sum.
    ServerCharSelectVerifiedInfo verified;
    verified.VibeHandle = info.VibeHandle;
    verified.Unused_0x04 = 0;
    verified.ServerTime = g_ElapsedTimeAccum + g_ServerTimeBase;
    g_ClientInterface->SendServerCharSelectVerified(sessionID, verified);

    // The result code is not tested.
    int affiliationVibe = slot.RepVibe;
    unsigned int affiliation = NO_AFFILIATION;
    ::Reputation::Vibe::GetAffiliation(affiliationVibe, affiliation, false);

    g_ClientInterface->SendServerMiscObjUpdateAffiliation(sessionID, slot.ShipObjectID, affiliation);

    ::operator delete(info.Relations);
}

// A no-op in Server.dll; rpclocal's version sends FLPACKET_CLIENT_REQUESTNEWCHARINFO.
// Retail: 0x06ce1050
void IServerImpl::NewCharacterInfoReq(unsigned int /*session_id*/) {}

// Retail: 0x06d45670
void IServerImpl::CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID) {
    // The original has no guard, so a session nobody logged into reaches the account
    // through a null or stale pointer; here it is refused, as the sibling methods do.
    if (!g_Players.IsValid(sessionID)) return;
    if (g_Players.CreateNewCharacter(info, sessionID)) {
        CharacterInfoReq(sessionID, false);
    } else {
        CharacterInfoReq(sessionID, true);
    }
}

void IServerImpl::DestroyCharacter(const CharacterID& charID, unsigned int sessionID) {
    if (!g_Players.IsValid(sessionID)) return;
    PlayerSlot* player = &g_Players[sessionID];

    // The result is ignored.
    player->DestroyCharacter(charID, sessionID);

    CharacterInfoReq(sessionID, false);
}

// Retail: 0x06d45380
void IServerImpl::CharacterSkipAutosave(unsigned int sessionID) {
    PlayerSlot* p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    p->SkipNextAutosave();
}

// The in-base request family. Every member but ReqHullStatus gates on
// `SinglePlayer() || EnteredBaseID != 0` (an unmasked test of the base BaseEnter wrote)
// on a slot indexed raw: no PlayerDB::IsValid, no client-id test.

// Retail: 0x06d17300
void IServerImpl::ReqShipArch(unsigned int archID, unsigned int sessionID) {
    if (!SinglePlayer() && g_Players[sessionID].EnteredBaseID == 0) return;
    g_Players[sessionID].SetShipArch(archID);
}
// ReqHullStatus -- the one member of the family that validates the session first. The
// x87 clamp keeps NaN (only a true `< 0` is zeroed).
// Retail: 0x06d17340
void IServerImpl::ReqHullStatus(float hullStatus, unsigned int sessionID) {
    if (!g_Players.IsValid(sessionID)) return;
    if (!SinglePlayer() && g_Players[sessionID].EnteredBaseID == 0) return;
    if ((g_Players[sessionID].CurrentBase & FLIDMaker::ID_VALUE_MASK) == 0) return;
    if (hullStatus < 0.0f) hullStatus = 0.0f;
    g_Players[sessionID].SetRelativeHealth(hullStatus, true);
}
// Retail: 0x06d173e0
void IServerImpl::ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, unsigned int sessionID) {
    if (!SinglePlayer() && g_Players[sessionID].EnteredBaseID == 0) return;
    g_Players[sessionID].SetCollisionGroups(groups);
}
// Retail: 0x06d17420
void IServerImpl::ReqEquipment(const EquipDescList& equipment, unsigned int sessionID) {
    if (!SinglePlayer() && g_Players[sessionID].EnteredBaseID == 0) return;
    g_Players[sessionID].LoadEquipment(equipment);
}

// ReqCargo is empty, like Connect: the packet is dead on the server side, with no
// EquipDescList change and no broadcast. Cargo state arrives through ReqAddItem /
// ReqRemoveItem / ReqEquipment.
// Retail: 0x06d28880
void IServerImpl::ReqCargo(const EquipDescList& cargo, unsigned int sessionID) {
    (void)cargo;
    (void)sessionID;
}
// ReqAddItem -- PlayerData::AddEquipment with a local CacheString. hardpoint goes to
// StringAlloc unchecked (StringAlloc maps null to its empty string).
// Retail: 0x06d17460
void IServerImpl::ReqAddItem(unsigned int archID, const char* hardpoint, int count, float health,
                    unsigned char mounted, unsigned int sessionID) {
    if (!SinglePlayer() && g_Players[sessionID].EnteredBaseID == 0) return;
    CacheString hp;
    hp.Value = StringAlloc(hardpoint, false);
    g_Players[sessionID].AddEquipment(archID, hp, count, health, mounted,
                                      /*mission*/false, /*notify*/true);
}
// ReqRemoveItem -- PlayerData::RemoveEquipment without the notification: the client asked
// for the removal and already knows.
// Retail: 0x06d174e0
void IServerImpl::ReqRemoveItem(unsigned short equipID, int count, unsigned int sessionID) {
    if (!SinglePlayer() && g_Players[sessionID].EnteredBaseID == 0) return;
    g_Players[sessionID].RemoveEquipment(equipID, count, /*notify*/false);
}
// ReqModifyItem -- the original passes a sixth argument, a literal 0, that
// PlayerData::ModifyEquipment never reads; it is dropped here.
// Retail: 0x06d17530
void IServerImpl::ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health,
                       unsigned char mounted, unsigned int sessionID) {
    if (!SinglePlayer() && g_Players[sessionID].EnteredBaseID == 0) return;
    CacheString hp;
    hp.Value = StringAlloc(hardpoint, false);
    g_Players[sessionID].ModifyEquipment(equipID, hp, count, health, mounted);
}

// Retail: 0x06d175a0
void IServerImpl::ReqSetCash(int cash, unsigned int sessionID) {
    if (!SinglePlayer() && g_Players[sessionID].EnteredBaseID == 0) return;
    g_Players[sessionID].SetCash(cash);
}

// Retail: 0x06d175e0
void IServerImpl::ReqChangeCash(int delta, unsigned int sessionID) {
    // AdjustCash without adding to TotalEarned.
    if (!SinglePlayer() && g_Players[sessionID].EnteredBaseID == 0) return;
    g_Players[sessionID].AdjustCash(delta, false);
}

// IServerImpl::BaseEnter -- the system change is keyed on ExitedBaseID rather than on
// comparing systems; SYSTEM_ENTER carries the same SystemEnterMessage CharacterSelect and
// RequestCreateShip send. Outside single player: ResetTotalEarned, then SnapshotEquipment.
// Retail: 0x06d17630
void IServerImpl::BaseEnter(unsigned int baseID, unsigned int sessionID) {
    if (!g_Players.IsValid(sessionID)) return;
    PlayerData& slot = g_Players[sessionID];
    // The original enters the base for a session with no character loaded, and Content
    // then uses a player state it has not made; here the request is ignored until a
    // character is selected.
    if (!slot.HasSelectedCharacter()) return;
    if ((slot.EnteredBaseID & FLIDMaker::ID_VALUE_MASK) != 0) return;

    unsigned int const exitedBase = slot.ExitedBaseID;
    Universe::IBase const* base = Universe::GetBase(baseID);
    if (base == nullptr) return;

    if (exitedBase != 0 && baseID != 0 && exitedBase != baseID) {
        unsigned int const oldSystem = slot.SystemID;
        unsigned int const newSystem = base->SystemID;
        pub::Controller::SystemExitMessage leaveEvent = { oldSystem, newSystem, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &leaveEvent);
        slot.SystemID = newSystem;
        // Value-initialised: arrivalObjID and position are zero.
        pub::Controller::SystemEnterMessage enterEvent = pub::Controller::SystemEnterMessage();
        enterEvent.SystemID = newSystem;
        enterEvent.OtherSystemID = oldSystem;
        enterEvent.PlayerID = sessionID;
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_ENTER, &enterEvent);
    }

    slot.CurrentBase = baseID;
    slot.LastBaseID = baseID;
    slot.EnteredBaseID = baseID;

    GetBaseDB()->LoadBase(sessionID, baseID);

    pub::Controller::BaseMessage baseEvent = { baseID, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::BASE_ENTER, &baseEvent);

    if (!SinglePlayer()) {
        g_Players[sessionID].ResetTotalEarned();
        g_Players[sessionID].SnapshotEquipment();
    }
}

// IServerImpl::BaseExit -- the original inlines LocationInfoRequest and LocationExit (same
// order, same arguments); here they are called. The base id is compared raw against
// EnteredBaseID.
// Retail: 0x06d177b0
void IServerImpl::BaseExit(unsigned int baseID, unsigned int sessionID) {
    if (!g_Players.IsValid(sessionID)) return;
    if ((g_Players[sessionID].EnteredBaseID & FLIDMaker::ID_VALUE_MASK) == 0) {
        g_Players[sessionID].SendClientNullPacket();
        return;
    }
    if (baseID != g_Players[sessionID].EnteredBaseID) {
        g_Players[sessionID].SendClientNullPacket();
        return;
    }
    if ((g_Players[sessionID].CurrentLocation & FLIDMaker::ID_VALUE_MASK) != 0) {
        LocationInfoRequest(g_Players[sessionID].CurrentLocation, sessionID, false);
        LocationExit(g_Players[sessionID].CurrentLocation, sessionID);
    }

    pub::Controller::BaseMessage exitEvent = { baseID, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::BASE_EXIT, &exitEvent);
    GetBaseDB()->UnloadBase(sessionID, baseID);
    g_Players[sessionID].AutoSave();

    g_Players[sessionID].ExitedBaseID = g_Players[sessionID].CurrentBase;
    g_Players[sessionID].CurrentBase = 0;
    g_Players[sessionID].EnteredBaseID = 0;
}

// IServerImpl::LocationEnter -- a FindLocation miss FDUMPs inside BaseDB.
// Retail: 0x06d17970
void IServerImpl::LocationEnter(unsigned int locationID, unsigned int sessionID) {
    if (!g_Players.IsValid(sessionID)) return;
    if ((g_Players[sessionID].CurrentLocation & FLIDMaker::ID_VALUE_MASK) != 0) return;
    if ((g_Players[sessionID].CurrentBase & FLIDMaker::ID_VALUE_MASK) == 0) return;
    if (GetBaseDB()->FindLocation(locationID) == nullptr) return;
    g_Players[sessionID].CurrentLocation = locationID;
    GetBaseDB()->EnterLocation(sessionID, locationID);
    pub::Controller::LocationMessage roomEvent = { locationID, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::LOCATION_ENTER, &roomEvent);
}

// IServerImpl::LocationExit -- the id is compared raw. BaseDB::ExitLocation tears down
// the NPC characters; the content unsubscribe is LocationInfoRequest(.., false)'s job.
// Retail: 0x06d17a10
void IServerImpl::LocationExit(unsigned int locationID, unsigned int sessionID) {
    if (!g_Players.IsValid(sessionID)) return;
    if ((g_Players[sessionID].CurrentBase & FLIDMaker::ID_VALUE_MASK) == 0 ||
        (g_Players[sessionID].CurrentLocation & FLIDMaker::ID_VALUE_MASK) == 0 ||
        g_Players[sessionID].CurrentLocation != locationID) {
        g_Players[sessionID].SendClientNullPacket();
        return;
    }
    pub::Controller::LocationMessage roomEvent = { locationID, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::LOCATION_EXIT, &roomEvent);
    GetBaseDB()->ExitLocation(sessionID, locationID);
    g_Players[sessionID].CurrentLocation = 0;
}

// IServerImpl::BaseInfoRequest -- full == true subscribes the session, false unsubscribes
// it.
// Retail: 0x06d17ad0
void IServerImpl::BaseInfoRequest(unsigned int baseID, unsigned int sessionID, bool full) {
    if (!g_Players.IsValid(sessionID)) return;
    PlayerSlot* player = &g_Players[sessionID];
    // A subscribe is honoured only for the base the player is in (raw compare, no
    // ID_VALUE_MASK).
    if (full && baseID != player->CurrentBase) return;

    // The accessor's result is tested as in the original; it returns a static's address,
    // so this never fails.
    if (GetBaseDB() == nullptr) return;
    GetBaseDB()->BaseInfo(sessionID, baseID, full);
}
// IServerImpl::LocationInfoRequest -- a room miss FDUMPs and returns.
// Retail: 0x06d17b40
void IServerImpl::LocationInfoRequest(unsigned int locationID, unsigned int sessionID, bool full) {
    if (!g_Players.IsValid(sessionID)) return;
    PlayerSlot* player = &g_Players[sessionID];
    // Unmasked compare.
    if (full && locationID != player->CurrentLocation) return;

    if (GetBaseDB() == nullptr) return;
    GetBaseDB()->LocationInfo(sessionID, locationID, full);
}
// IServerImpl::GFObjSelect -- slot indexed raw, no session validation at all.
// Retail: 0x06d45710
void IServerImpl::GFObjSelect(unsigned int objectID, unsigned int sessionID) {
    unsigned int const currentBase = g_Players[sessionID].CurrentBase;
    if ((currentBase & FLIDMaker::ID_VALUE_MASK) == 0) return;
    if (Universe::GetBase(currentBase) == nullptr) return;
    pub::Controller::BarCharacterSelectMessage selectEvent = { objectID, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::GF_OBJ_SELECT, &selectEvent);
}
// GFGoodVaporized -- no session test; the struct's three fields plus the session id go
// out as GF_GOOD_VAPORIZED. What the fields mean is not known.
// Retail: 0x06d17c30
void IServerImpl::GFGoodVaporized(const GFGoodVaporizedInfo& info, unsigned int sessionID) {
    pub::Controller::GoodVaporizedMessage msgData = { info.Field_0x00, info.Field_0x04,
                                                       info.Field_0x08, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::GF_GOOD_VAPORIZED, &msgData);
}
// Accepted is a single byte; the padding after it stays unwritten.
// Retail: 0x06d45770
void IServerImpl::MissionResponse(unsigned int offerID, unsigned long offerKind,
                                 unsigned char accepted, unsigned int sessionID) {
    pub::Controller::MissionResponseMessage message;
    message.Kind = offerKind;
    message.OfferID = offerID;
    message.Accepted = accepted;
    message.PlayerID = sessionID;
    Server_ControllerDispatch(0, pub::Controller::Message::MISSION_RESPONSE, &message);
}
// TradeResponse -- no session or size test. TRADE_RESPONSE carries a TradeResponseInfo's
// members followed by the session id; the padding after Flag08 is never written.
// Retail: 0x06d45840
void IServerImpl::TradeResponse(const unsigned char* data, int size, unsigned int sessionID) {
    MarshalBuffer buffer;
    buffer.UseReadBuffer(data, size);
    TradeResponseInfo info;
    info.Unmarshal(&buffer);

    struct TradeResponseMessage {
        // Field00 and Field04 are copied from TradeResponseInfo; no client builds the info
        // and no controller reads TRADE_RESPONSE.
        int Field00;
        int Field04;
        bool Flag08;
        CGoodDescList OfferedGoods;
        CGoodDescList RequestedGoods;
        unsigned int SessionID;
    };
    TradeResponseMessage message;
    message.Field00 = info.Field00;
    message.Flag08 = info.Flag08;
    message.Field04 = info.Field04;
    message.OfferedGoods = info.OfferedGoods;                     // appending operator=
    message.RequestedGoods = info.RequestedGoods;
    message.SessionID = sessionID;
    Server_ControllerDispatch(0, pub::Controller::Message::TRADE_RESPONSE, &message);
}

// GFGoodBuy -- no session test.
// Retail: 0x06d17bb0
void IServerImpl::GFGoodBuy(const GFGoodBuyInfo& info, unsigned int sessionID) {
    pub::Controller::GoodBuyMessage msgData = { info.BaseID, info.Null04, info.GoodID,
                                                 info.Count, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::GF_GOOD_BUY, &msgData);
}
// GFGoodSell -- no session test.
// Retail: 0x06d17bf0
void IServerImpl::GFGoodSell(const GFGoodSellInfo& info, unsigned int sessionID) {
    pub::Controller::GoodSellMessage msgData = { info.BaseID, info.GoodID, info.Count, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::GF_GOOD_SELL, &msgData);
}

// Retail: 0x06d459d0
void IServerImpl::SaveGame(const CharacterID& charID, const wchar_t* description,
                  unsigned int sessionID) {
    // Single player only, a live session, and not in a ship (no in-base exception), then
    // PlayerData::SaveGame with a zero descrip_strid.
    if (!SinglePlayer()) return;
    PlayerSlot* p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    if ((p->ShipObjectID & FLIDMaker::ID_VALUE_MASK) != 0) return;
    p->SaveGame(charID.Buffer, description, 0);
}
// MissionSaveB -- single player only, a live session, then PlayerData::MissionSave; the
// mission id is the save's descrip_strid.
// Retail: 0x06d45a30
void IServerImpl::MissionSaveB(unsigned int sessionID, unsigned long missionID) {
    if (!SinglePlayer()) return;
    PlayerSlot* p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    p->MissionSave((unsigned int)missionID);
}

// InterfaceItemUsed -- no session test.
// Retail: 0x06d457b0
void IServerImpl::InterfaceItemUsed(unsigned int sessionID, unsigned int itemID) {
    pub::Controller::InterfaceItemUsedMessage msgData = { sessionID, itemID };
    Server_ControllerDispatch(0, pub::Controller::Message::INTERFACE_ITEM_USED, &msgData);
}
void IServerImpl::AbortMission(unsigned int sessionID, unsigned int missionID) {
    pub::Controller::AbortMissionMessage msgData = { sessionID, missionID };
    Server_ControllerDispatch(0, pub::Controller::Message::ABORT_MISSION, &msgData);
    g_ServerStats.AbortMissionCount++;
}
void IServerImpl::RTCDone(unsigned int sessionID, unsigned int rtcID) {
    pub::Controller::RTCDoneMessage msgData = { sessionID, rtcID };
    Server_ControllerDispatch(0, pub::Controller::Message::RTC_DONE, &msgData);
}

// ReqDifficultyScale -- single player only; clamps to [0.0, 2.0] and stores it in
// DifficultyScale.
// Retail: 0x06d45a90
void IServerImpl::ReqDifficultyScale(float scale, unsigned int sessionID) {
    if (!SinglePlayer()) return;
    PlayerSlot* p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    // The x87 tests are written as negations so a NaN goes the same way as in the
    // original: below, equal or unordered takes the 0.0f arm; not-below or unordered
    // then takes the 2.0f arm.
    if (!(scale > 0.0f)) scale = 0.0f;
    if (!(scale < 2.0f)) scale = 2.0f;
    p->DifficultyScale = scale;
}
// Ignores `this` and reads PlayerDB::m_ServerID through g_Players; IServerImpl embeds no
// PlayerDB.
// Retail: 0x06d453d0
unsigned int IServerImpl::GetServerID() { return g_Players.GetServerID(); }
// The signature of g_Players' server account (CPlayerAccount::GetAccountNameSigChar).
// Retail: 0x06d453e0
const char* IServerImpl::GetServerSig() { return g_Players.GetServerSig(); }

// PushToServer -- a no-op in Server.dll. IServerImpl's own virtual, not an IServer
// override. The packet queue lives in rpclocal's IServerImpl::PushToServer.
// Retail: 0x06ce1050
void IServerImpl::PushToServer(CDAPacket* /*packet*/) {}

// Non-virtual export.
// Retail: 0x06d45af0
void IServerImpl::GetServerStats(ServerStats& outStats) {
    outStats = g_ServerStats;
    unsigned int playerCount = 0;
    PlayerData* slot = g_Players.TraverseActive(nullptr);
    while (slot != nullptr) {
        ++playerCount;
        slot = g_Players.TraverseActive(slot);
    }
    outStats.Reserved3 = 0;
    outStats.Reserved2 = 0;
    outStats.Reserved1 = 0;
    outStats.PlayerCount = playerCount;
}

// Helpers local to this file.
namespace
{
    // Reads [Freelancer] initial_world from freelancer.ini.
    // Retail: 0x06d448d0
    void Server_ReadWorldINI(const char* configPath) {
        INIReader reader;
        if (!reader.Open(configPath, false)) return;
        while (reader.ReadHeader()) {
            if (!reader.IsHeader("Freelancer"))
                continue;
            while (reader.ReadValue()) {
                if (!reader.IsValue("initial_world"))
                    continue;
                // No null test on the returned pointer. The original's copy is
                // unbounded; here it truncates at the buffer size. Reading stops once
                // the value is found.
                const char* val = reader.GetValueString();
                strncpy_s(g_InitialWorldPath, sizeof(g_InitialWorldPath), val, _TRUNCATE);
                return;
            }
        }
    }

    // Server_LoadWorldState -- called only from Startup in multiplayer. The MP twin of
    // Server_LoadSinglePlayerState over the initial_world file; the open result is not
    // tested.
    // Retail: 0x06d44ca0
    void Server_LoadWorldState() {
        // Retail builds the path in place (same buffer as dir and output); the
        // modern CRT's _makepath may pre-fill its output in debug builds, so the
        // dir half gets its own buffer. The resulting string is the same.
        char dataPath[0x104];
        DALib::g_DataFileSystem->GetFileSysPath(dataPath, 0x104);
        char worldPath[0x104];
        _makepath(worldPath, nullptr, dataPath, g_InitialWorldPath, nullptr);

        INIReader reader;
        reader.Open(worldPath, false);

        INIReader::State saved;
        reader.GetState(saved);
        double time = 0.0;
        if (reader.ReadHeader()) {
            do {
                if (!reader.IsHeader("Time"))
                    continue;
                reader.ReadValue();
                time = reader.GetValueFloat(0);
                break;
            } while (reader.ReadHeader());
        }
        reader.SetState(saved);
        g_ServerTimeBase = time;
        g_TimingDelta.Start();
        ::Reputation::FreeFeelings();
        ::Reputation::LoadFeelings(reader);
        Server_ControllerDispatch(0, pub::Controller::Message::LOAD_GAME, &reader);
    }
} // namespace

// See StarSystem.h.
unsigned char g_AllowPvp = 1;

// Server_FormatTString256 -- only caller: the timer firing (PubMisc.cpp). The vsprintf
// into the local buffer is unbounded, as in the original; the FixedString<256>
// assignment is inlined.
// Retail: 0x06d5f040
void Server_FormatTString256(FixedString<256>* out, char const* fmt, ...) {
    char local[0x100];
    va_list args;
    va_start(args, fmt);
    vsprintf(local, fmt, args);
    va_end(args);
    unsigned int len = (unsigned int)strlen(local);
    if (len >= 0x100)
        len = 0xff;
    memcpy(out->Data, local, len);
    out->Data[len] = '\0';
    out->Length = len;
}

// g_Server -- the exported IServerImpl object, undecorated, so it is an extern "C" data
// symbol. FLServer.exe and RemoteClient.dll import it by name and call members on it
// directly; inside Server.dll the original calls through the global directly, the other
// translation units here through GetServerInterface()/GetChatServerInterface() (same
// dynamic type, same member). Declared in src/include/Server/IServerImpl.h.
extern "C" SERVER_API IServerImpl g_Server;
IServerImpl g_Server;

extern "C" {
    // Retail: 0x06d44760
    SERVER_API IServer* __cdecl GetServerInterface() { return &g_Server; }
    // Server + 4, the IChatServer subobject (second base).
    // Retail: 0x06d44770
    SERVER_API void* __cdecl GetChatServerInterface() {
        return static_cast<IChatServer*>(&g_Server);
    }
}

// Variables local to this file.
namespace
{
    HMODULE g_Instance = nullptr;
} // namespace

BOOL WINAPI DllMain(HMODULE module, DWORD fdwReason, LPVOID reserved) {
    if (fdwReason == DLL_PROCESS_ATTACH) { g_Instance = module; DisableThreadLibraryCalls(module); }
    return TRUE;
}
