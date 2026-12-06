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
#include "Server/IServerImpl.h"   // IServerImpl, Server
#include "Space/SrvGameObject.h"
#include "Common/DataConfig.h" // DataConfig::startup / shutdown
#include "Common/Timing.h" // Timing::Delta
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/GoodList.h"
#include "Common/Universe.h"
#include "Server/PlayerData.h"
#include "Server/ISave.h"     // ISave (Server_SaveSinglePlayerState)
#include "Server/CharacterSet.h" // CharacterSet (CharacterInfoReq)
#include "Common/CmnMisc.h"      // safe_strcpy (CharacterSelect key)
#include "Server/Controller.h"
#include "Server/StarSystem.h"
#include "GF/BaseDB.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h" // ServerSetReputationInfo / ServerCharSelectVerifiedInfo
#include "DALib/DALib.h"           // DALib::g_Data (FUN_06d44ca0)
#include "ReadFile/ReadFile.h"        // IFileSystem::GetFileSysPath (+0x84)
#include "Common/PhySys.h"
#include "Common/AsteroidSystem.h"   // CmnAsteroid::Update
#include "Common/AnimDB.h"     // AnimDB::Update (FUN_06d10320)
#include "ServerInternal.h"
#include <windows.h>
#include <mmsystem.h>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <list>
#include <cstring>

#pragma comment(lib, "winmm.lib")

// Retail exports IClient's default ctor, copy ctor and operator= (rpclocal ships
// ??0IClient@@QAE@XZ / ??4IClient@@QAEAAV0@ABV0@@Z beside ??_7IClient@@6B@; Server.dll
// re-exports all three, defined below). The class is abstract and has no data, so
// all three are trivial.
IClient::IClient() {}
IClient::IClient(const IClient& other) { (void)other; }
IClient& IClient::operator=(const IClient& other) { (void)other; return *this; }

// .data:06d8fb14 -- accessed by SendGroupID/SendSystemID in PlayerDB.cpp
IClient* g_ClientInterface = nullptr;
// .data:06d8fb18 -- the IChatClient half of rpclocal's Client object; CPlayerGroup's
// group/chat senders call its single slot (see PlayerGroup.cpp). Nothing in retail
// writes it after Startup, so it outlives Shutdown with its stale value.
IChatClient* g_ChatClientInterface = nullptr;
// Variables local to this file.
namespace
{
    // Retail's server clock is TWO doubles plus the Delta at .data:06d8f970: FUN_06d447b0
    // returns DAT_06d8fb28 + DAT_06d8fb20. g_ElapsedTimeAccum (DAT_06d8fb28) is the running sum
    // ElapseTime adds read_dt() into, never reset; g_ServerTimeBase (DAT_06d8fb20) is the base a
    // loaded game or world file sets (FUN_06d44810, FUN_06d44ca0) and Startup zeroes.
    Timing::Delta g_TimingDelta;
} // namespace
double g_ElapsedTimeAccum = 0.0;
double g_ServerTimeBase = 0.0;

// Server_SaveSinglePlayerState -- retail FUN_06d447c0, cdecl (ISave*). The writer half of
// Server_LoadSinglePlayerState (FUN_06d44810, below); only called by
// PlayerData::SerializeToFile, in single player. The clock sum is narrowed to float.
void Server_SaveSinglePlayerState(ISave* writer) {
    writer->WriteSection("Time");
    writer->WriteFloat("seconds", (float)(g_ElapsedTimeAccum + g_ServerTimeBase));
    ::Reputation::Save(writer);
    Server_ControllerDispatch(0, pub::Controller::Message::SAVE_GAME, writer->GetFile());
}

// Server_LoadSinglePlayerState -- retail FUN_06d44810 (cdecl). Called only by the
// CharacterSelect worker FUN_06d4a5d0 in single player, on the reader it opened over the
// selected character file. The read_value result is ignored.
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

// .data:06d8f998, the 11-dword counter block GetServerStats copies out. Startup zero-fills
// it; Login bumps +0x04 / +0x0c, PlayerDB::logout +0x08 (PlayerDB.cpp),
// AbortMission +0x1c, EqObj::destroy +0x10 (.text:06ce825f).
ServerStats g_ServerStats = {};
// .data:DAT_06d8f9c8 -- [Freelancer] initial_world. Read also by
// PlayerDB::create_restart_file, hence external linkage.
char g_InitialWorldPath[260] = {0};

// Helpers local to this file.
namespace
{
    void Server_ReadWorldINI(const char* configPath);
    void Server_LoadWorldState();
} // namespace

// IServerImpl and the exported object `Server` (ordinal 524) are declared in
// src/include/Server/IServerImpl.h; `Server` is defined at the end of this file.

// Retail .text:06d44b70. Retail writes no boot diagnostics here.
bool IServerImpl::Startup(const StartupInfo& info) {
    g_ServerTimeBase = 0.0;             // the base only; g_ElapsedTimeAccum is not reset
    g_TimingDelta.Start();
    srand(timeGetTime());
    RefreshLoadingProgress();
    if (CreateID("Freelancer") == 0)
        return false;
    g_Players.Init(info.maxPlayers, info.allowNewPlayers != 0);
    RefreshLoadingProgress();
    // The MODULE path (first 0x104 bytes of SStartupInfo), not the INI path at +0x104.
    Server_LoadClientDll(info.modulePath);
    g_ClientInterface = Server_GetLoadedClientInterface();
    g_ChatClientInterface = Server_GetLoadedChatClientInterface();
    RefreshLoadingProgress();
    memset(&g_ServerStats, 0, sizeof(g_ServerStats));
    // DataConfig::startup returns 0 on success (DataConfig.cpp keeps that
    // convention); a failure skips the whole init block and is what Startup returns.
    // DataConfig::startup and FUN_06d448d0 take the INI path.
    const bool configOk = (DataConfig::Startup(info.iniPath, nullptr, nullptr) == 0);
    if (configOk) {
        Server_ReadWorldINI(info.iniPath);
        Server_LoadInitialDlls(info.iniPath);
        RefreshLoadingProgress();
        // MP only: FUN_06d44ca0.
        if (!SinglePlayer())
            Server_LoadWorldState();
        RefreshLoadingProgress();
        Server_SubsystemInit();
        RefreshLoadingProgress();
        Server_PlayerSubsystemInit(info.maxPlayers, info.allowPvp);
        RefreshLoadingProgress();
    }
    // IClient slot 10 (session init), reached on BOTH paths and called with no null test.
    g_ClientInterface->Startup(info.maxPlayers, info.port);
    RefreshLoadingProgress();
    return configOk;
}

void IServerImpl::Shutdown() {
    g_Players.LogoutAll();
    Server_CleanupPhysics();
    CObject::ReleaseAll();
    Server_SubsystemShutdown();
    Server_ControllerCleanup();
    DataConfig::Shutdown();
    if (g_ClientInterface) { // retail's own null test (06d451eb)
        // IClient slot 15 (+0x3c): tears the real client interface down.
        g_ClientInterface->Shutdown();
        Server_FreeClientDll();
        g_ClientInterface = nullptr;
    }
    g_Players.Free();
}

int IServerImpl::Update() {
    // IClient slot 16 (+0x40): the client-side pump, with no null test.
    g_ClientInterface->Update();
    return 1;
}

void IServerImpl::ElapseTime(float dt) {
    double realDt = g_TimingDelta.ReadDt();
    if (realDt < 0.0) realDt = 0.0;
    g_ElapsedTimeAccum += realDt;
    Server_PhysicsUpdate(dt);
    Server_SubsystemUpdate(dt);                // FUN_06d18860, given the dt argument
    Server_TimerTick(dt);
    Server_TimerFiring(dt);
}

// Slot 13: a no-op in retail (shared empty body 0x06ce1050).
void IServerImpl::SetActiveConnection(FLConnection /*conn*/) {}
// Slot 14: returns true (rpclocal 0x06d8f3f0; Server.dll 0x06d519e0).
bool IServerImpl::SwapConnections(FLConnection /*conn_a*/, FLConnection /*conn_b*/) { return true; }
void IServerImpl::Connect(const char* serverName, unsigned short* password) {}

// IServerImpl::DisConnect -- retail .text:06d44fd0. Only the masked ids are tested; the
// second call of each pair re-reads the id. `type` is ignored, as in retail.
void IServerImpl::DisConnect(unsigned int sessionID, FLConnection type) {
    (void)type;
    if (!g_Players.IsValid(sessionID)) return;
    // Retail calls through the global object, not `this`.
    if ((g_Players[sessionID].GetCurrentLocation() & 0x3fffffff) != 0) {
        g_Server.LocationInfoRequest(g_Players[sessionID].GetCurrentLocation(), sessionID, false);
        g_Server.LocationExit(g_Players[sessionID].GetCurrentLocation(), sessionID);
    }
    if ((g_Players[sessionID].GetCurrentBase() & 0x3fffffff) != 0) {
        g_Server.BaseInfoRequest(g_Players[sessionID].GetCurrentBase(), sessionID, false);
        g_Server.BaseExit(g_Players[sessionID].GetCurrentBase(), sessionID);
    }
    g_Players.Logout(sessionID);
}

// IServerImpl::OnConnect -- retail .text:06d45090: IClient slot 115 with &Players.m_Motd
// (.data:06d90280 = Players + 0x20), no null test on the interface. PlayerDB::SetMOTD
// sends the same pair to every connected session.
void IServerImpl::OnConnect(unsigned int sessionID) {
    g_ClientInterface->SendServerMiscObjUpdateMotd(sessionID, g_Players.GetMOTD());
}

void IServerImpl::Login(const LoginInfo& info, unsigned int sessionID) {
    // Outside single player, a slot that already has a client (+0x348 m_ClientID) is a
    // duplicate login and is dropped.
    bool isSP = SinglePlayer();
    if (!isSP) {
        PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
        if (player && player->GetClientID() != 0) return;
    }
    unsigned char result = g_Players.Login(info, sessionID);
    if (result == LOGIN_ACCEPTED) Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGIN, &sessionID);
    // IClient slot 12, FLPACKET_SERVER_LOGINRESPONSE; the status byte travels by reference.
    g_ClientInterface->SendServerLoginResponse(sessionID, result);
    // Retail reads back the stored login result here
    // before the statistics are counted.
    if (result == LOGIN_ACCEPTED) {
        g_ServerStats.loginSuccessCount++;
    } else {
        g_ServerStats.loginFailCount++;
    }
}

void IServerImpl::CharacterInfoReq(unsigned int sessionID, bool sendEmpty) {
    // Retail .text:06d45220.
    if (!g_Players.IsValid(sessionID)) return;

    CharacterSet set;

    // Only when the bool is false does the slot fill it (FUN_06d499c0); with the bool
    // set (CreateNewCharacter's failure path), the list goes out empty.
    if (!sendEmpty)
        g_Players[sessionID].BuildCharacterSet(set);

    // IClient slot 13, FLPACKET_SERVER_CHARACTERINFO; no null test on the interface.
    g_ClientInterface->SendServerCharacterInfo(sessionID, set);
}

void IServerImpl::CharacterSelect(const CharacterID& charID, unsigned int sessionID) {
    // Retail .text:06d453f0.
    if (!g_Players.IsValid(sessionID)) return;
    PlayerData& slot = g_Players[sessionID];

    // The worker FUN_06d4a5d0 (PlayerData.cpp); a miss or a failed load ends here.
    if (!slot.SelectCharacter(charID, sessionID)) return;

    // The SETREPUTATION argument. +0x04 is never written by retail (stack residue);
    // zeroed here.
    ServerSetReputationInfo info;
    info.attitude = 0.0f;
    info.affiliation = 0;
    info.rank = 0;
    info.relations = nullptr;
    info.relationCount = 0;
    info.Pad_0x15[0] = 0;
    info.Pad_0x15[1] = 0;
    info.Pad_0x15[2] = 0;
    info.displayName[0] = L'\0';
    info.vibeHandle = slot.GetRepVibe();
    info.relations = static_cast< ::Reputation::Relation*>(
        ::operator new(::Reputation::GroupCount() * 8));
    wchar_t const* vibeName = nullptr;
    ::Reputation::Vibe::Get(info.vibeHandle, info.affiliation, info.rank,
                            info.relationCount, info.relations, info.nameA,
                            info.nameB, vibeName);
    if (vibeName == nullptr) {
        info.displayName[0] = L'\0';
    } else {
        wcscpy(info.displayName, vibeName);                          // unbounded, as retail
    }

    // To every active slot.
    for (PlayerData* active = g_Players.TraverseActive(nullptr); active != nullptr;
         active = g_Players.TraverseActive(active)) {
        g_ClientInterface->SendServerSetReputation(active->GetClientID(), info);
    }

    // Value-initialised: arrivalObjID and position are zero.
    pub::Controller::SystemEnterMessage enterEvent = pub::Controller::SystemEnterMessage();
    enterEvent.systemID = slot.GetSystemID();
    enterEvent.otherSystemID = 0;
    enterEvent.playerID = sessionID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_ENTER, &enterEvent);

    // +0x04 is unwritten in retail; the time is FUN_06d447b0's sum.
    ServerCharSelectVerifiedInfo verified;
    verified.vibeHandle = info.vibeHandle;
    verified.Unused_0x04 = 0;
    verified.serverTime = g_ElapsedTimeAccum + g_ServerTimeBase;
    g_ClientInterface->SendServerCharSelectVerified(sessionID, verified);

    // The result code is not tested.
    int affiliationVibe = slot.GetRepVibe();
    unsigned int affiliation = NO_AFFILIATION;
    ::Reputation::Vibe::GetAffiliation(affiliationVibe, affiliation, false);

    g_ClientInterface->SendServerMiscObjUpdateAffiliation(sessionID, slot.GetShipObjectID(), affiliation);

    ::operator delete(info.relations);
}

// Slot 21: a no-op in Server.dll (shared empty body 0x06ce1050); rpclocal 0x06d8cdc0
// sends FLPACKET_CLIENT_REQUESTNEWCHARINFO.
void IServerImpl::NewCharacterInfoReq(unsigned int /*session_id*/) {}

void IServerImpl::CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID) {
    // Retail .text:06d45670 has no guard, so a session nobody logged into reaches the account
    // through a null or stale pointer (06d54173); the port refuses it, as the sibling slots do.
    if (!g_Players.IsValid(sessionID)) return;
    if (g_Players.CreateNewCharacter(info, sessionID)) {
        CharacterInfoReq(sessionID, false);
    } else {
        CharacterInfoReq(sessionID, true);
    }
}

void IServerImpl::DestroyCharacter(const CharacterID& charID, unsigned int sessionID) {
    // Retail .text:06d456b0.
    if (!g_Players.IsValid(sessionID)) return;
    PlayerSlot* player = &g_Players[sessionID];

    // FUN_06d49f60, result ignored (PlayerData.cpp).
    player->DestroyCharacter(charID, sessionID);

    CharacterInfoReq(sessionID, false);
}

void IServerImpl::CharacterSkipAutosave(unsigned int sessionID) {
    // Retail .text:06d45380: PlayerDB::is_valid inlined, then FUN_06d4c5f0(slot).
    PlayerSlot* p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    p->SkipNextAutosave();
}

// The in-base request family, .text:06d17300 .. 06d1761b. Every member but
// ReqHullStatus gates on `SinglePlayer() || m_EnteredBaseID != 0` (+0x3F4, an UNMASKED
// dword test, the base BaseEnter wrote) on a slot indexed RAW -- no PlayerDB::is_valid,
// no client-id test.

// ReqShipArch -- retail .text:06d17300; FUN_06d4ec10 is PlayerData::SetShipArch.
void IServerImpl::ReqShipArch(unsigned int archID, unsigned int sessionID) {
    if (!SinglePlayer() && g_Players[sessionID].GetEnteredBaseID() == 0) return;
    g_Players[sessionID].SetShipArch(archID);
}
// ReqHullStatus -- retail .text:06d17340, the one member of the family that validates
// the session first. The x87 clamp keeps NaN (only a true `< 0` is zeroed).
// FUN_06d4ed10 is PlayerData::SetRelativeHealth.
void IServerImpl::ReqHullStatus(float hullStatus, unsigned int sessionID) {
    if (!g_Players.IsValid(sessionID)) return;
    if (!SinglePlayer() && g_Players[sessionID].GetEnteredBaseID() == 0) return;
    if ((g_Players[sessionID].GetCurrentBase() & 0x3fffffff) == 0) return;
    if (hullStatus < 0.0f) hullStatus = 0.0f;
    g_Players[sessionID].SetRelativeHealth(hullStatus, true);
}
// ReqCollisionGroups -- retail .text:06d173e0; FUN_06d4f320.
void IServerImpl::ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, unsigned int sessionID) {
    if (!SinglePlayer() && g_Players[sessionID].GetEnteredBaseID() == 0) return;
    g_Players[sessionID].SetCollisionGroups(groups);
}
// ReqEquipment -- retail .text:06d17420; FUN_06d4eeb0.
void IServerImpl::ReqEquipment(const EquipDescList& equipment, unsigned int sessionID) {
    if (!SinglePlayer() && g_Players[sessionID].GetEnteredBaseID() == 0) return;
    g_Players[sessionID].LoadEquipment(equipment);
}

// Slot 29: ReqCargo -- retail .text:06d28880 is empty (ordinal 366, ICF-folded with
// Connect, ordinal 83; vtable .rdata:06d65bcc + 0x74). The packet is dead on the server
// side: no EquipDescList change, no broadcast. Cargo state arrives through ReqAddItem /
// ReqRemoveItem / ReqEquipment.
void IServerImpl::ReqCargo(const EquipDescList& cargo, unsigned int sessionID) {
    (void)cargo;
    (void)sessionID;
}
// ReqAddItem -- retail .text:06d17460; FUN_06d4efc0 with a CacheString built on the
// stack. hardpoint goes to StringAlloc unchecked (the port's StringAlloc maps null to
// its empty string).
void IServerImpl::ReqAddItem(unsigned int archID, const char* hardpoint, int count, float health,
                    unsigned char mounted, unsigned int sessionID) {
    if (!SinglePlayer() && g_Players[sessionID].GetEnteredBaseID() == 0) return;
    CacheString hp;
    hp.m_Value = StringAlloc(hardpoint, false);
    g_Players[sessionID].AddEquipment(archID, hp, count, health, mounted,
                                      /*bMission*/false, /*bNotify*/true);
}
// ReqRemoveItem -- retail .text:06d174e0, tail call to FUN_06d4f100 with bNotify = 0:
// no IClient slot 27, the client asked for the removal and already knows.
void IServerImpl::ReqRemoveItem(unsigned short equipID, int count, unsigned int sessionID) {
    if (!SinglePlayer() && g_Players[sessionID].GetEnteredBaseID() == 0) return;
    g_Players[sessionID].RemoveEquipment(equipID, count, /*bNotify*/false);
}
// ReqModifyItem -- retail .text:06d17530; FUN_06d4f170 takes six stack dwords but reads
// five, so the port drops the trailing literal 0.
void IServerImpl::ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health,
                       unsigned char mounted, unsigned int sessionID) {
    if (!SinglePlayer() && g_Players[sessionID].GetEnteredBaseID() == 0) return;
    CacheString hp;
    hp.m_Value = StringAlloc(hardpoint, false);
    g_Players[sessionID].ModifyEquipment(equipID, hp, count, health, mounted);
}

void IServerImpl::ReqSetCash(int cash, unsigned int sessionID) {
    // Retail .text:06d175a0: the in-base gate, then FUN_06d4f480 (PlayerData::SetCash).
    // Cash is an int (?ReqSetCash@...@@UAEXHI@Z).
    if (!SinglePlayer() && g_Players[sessionID].GetEnteredBaseID() == 0) return;
    g_Players[sessionID].SetCash(cash);
}

void IServerImpl::ReqChangeCash(int delta, unsigned int sessionID) {
    // Retail .text:06d175e0: the in-base gate, then FUN_06d4f4e0(delta, false) --
    // PlayerData::AdjustCash without the +0x320 total.
    if (!SinglePlayer() && g_Players[sessionID].GetEnteredBaseID() == 0) return;
    g_Players[sessionID].AdjustCash(delta, false);
}

// IServerImpl::BaseEnter -- retail .text:06d17630. The system change is keyed on
// +0x410 m_ExitedBaseID, not on comparing systems; 0x3b carries the same seven-dword
// shape CharacterSelect and RequestCreateShip send. Outside single player:
// FUN_06d4f560 then FUN_06d4fc30.
void IServerImpl::BaseEnter(unsigned int baseID, unsigned int sessionID) {
    if (!g_Players.IsValid(sessionID)) return;
    PlayerData& slot = g_Players[sessionID];
    // Retail (06d17630) enters the base for a session with no character loaded, and Content
    // then uses a player state it has not made; the port ignores the request until a
    // character is selected.
    if (!slot.HasSelectedCharacter()) return;
    if ((slot.GetEnteredBaseID() & 0x3fffffff) != 0) return;

    unsigned int const exitedBase = slot.GetExitedBaseID();
    Universe::IBase const* base = Universe::GetBase(baseID);
    if (base == nullptr) return;

    if (exitedBase != 0 && baseID != 0 && exitedBase != baseID) {
        unsigned int const oldSystem = slot.GetSystemID();
        unsigned int const newSystem = base->m_SystemID;   // IBase vtable +0x10
        pub::Controller::SystemExitMessage leaveEvent = { oldSystem, newSystem, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &leaveEvent);
        slot.SetSystemID(newSystem);
        // Value-initialised: arrivalObjID and position are zero.
        pub::Controller::SystemEnterMessage enterEvent = pub::Controller::SystemEnterMessage();
        enterEvent.systemID = newSystem;
        enterEvent.otherSystemID = oldSystem;
        enterEvent.playerID = sessionID;
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_ENTER, &enterEvent);
    }

    slot.SetCurrentBase(baseID);
    slot.SetLastBaseID(baseID);
    slot.SetEnteredBaseID(baseID);

    GetBaseDB()->LoadBase(sessionID, baseID);   // FUN_06d14230

    pub::Controller::BaseMessage baseEvent = { baseID, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::BASE_ENTER, &baseEvent);

    if (!SinglePlayer()) {
        g_Players[sessionID].ResetTotalEarned();
        g_Players[sessionID].SnapshotEquipment();
    }
}

// IServerImpl::BaseExit -- retail .text:06d177b0. Retail inlines LocationInfoRequest
// and LocationExit (same order, same arguments); the port calls them. The base id is
// compared raw against m_EnteredBaseID. FUN_06d4c430 is the autosave.
void IServerImpl::BaseExit(unsigned int baseID, unsigned int sessionID) {
    if (!g_Players.IsValid(sessionID)) return;
    if ((g_Players[sessionID].GetEnteredBaseID() & 0x3fffffff) == 0) {
        g_Players[sessionID].SendClientNullPacket();
        return;
    }
    if (baseID != g_Players[sessionID].GetEnteredBaseID()) {
        g_Players[sessionID].SendClientNullPacket();
        return;
    }
    if ((g_Players[sessionID].GetCurrentLocation() & 0x3fffffff) != 0) {
        LocationInfoRequest(g_Players[sessionID].GetCurrentLocation(), sessionID, false);
        LocationExit(g_Players[sessionID].GetCurrentLocation(), sessionID);
    }

    pub::Controller::BaseMessage exitEvent = { baseID, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::BASE_EXIT, &exitEvent);
    GetBaseDB()->UnloadBase(sessionID, baseID);   // FUN_06d142c0
    g_Players[sessionID].AutoSave();

    g_Players[sessionID].SetExitedBaseID(g_Players[sessionID].GetCurrentBase());
    g_Players[sessionID].SetCurrentBase(0);
    g_Players[sessionID].SetEnteredBaseID(0);
}

// IServerImpl::LocationEnter -- retail .text:06d17970. A FindLocation miss FDUMPs
// inside BaseDB.
void IServerImpl::LocationEnter(unsigned int locationID, unsigned int sessionID) {
    if (!g_Players.IsValid(sessionID)) return;
    if ((g_Players[sessionID].GetCurrentLocation() & 0x3fffffff) != 0) return;
    if ((g_Players[sessionID].GetCurrentBase() & 0x3fffffff) == 0) return;
    if (GetBaseDB()->FindLocation(locationID) == nullptr) return;
    g_Players[sessionID].SetCurrentLocation(locationID);
    GetBaseDB()->EnterLocation(sessionID, locationID);
    pub::Controller::LocationMessage roomEvent = { locationID, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::LOCATION_ENTER, &roomEvent);
}

// IServerImpl::LocationExit -- retail .text:06d17a10 (BaseExit inlines it). The id is
// compared raw. BaseDB::ExitLocation tears down the NPC characters; the content
// unsubscribe is LocationInfoRequest(.., false)'s job.
void IServerImpl::LocationExit(unsigned int locationID, unsigned int sessionID) {
    if (!g_Players.IsValid(sessionID)) return;
    if ((g_Players[sessionID].GetCurrentBase() & 0x3fffffff) == 0 ||
        (g_Players[sessionID].GetCurrentLocation() & 0x3fffffff) == 0 ||
        g_Players[sessionID].GetCurrentLocation() != locationID) {
        g_Players[sessionID].SendClientNullPacket();
        return;
    }
    pub::Controller::LocationMessage roomEvent = { locationID, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::LOCATION_EXIT, &roomEvent);
    GetBaseDB()->ExitLocation(sessionID, locationID);   // FUN_06d143e0
    g_Players[sessionID].SetCurrentLocation(0);
}

// IServerImpl::BaseInfoRequest -- retail .text:06d17ad0, then FUN_06d14570.
// b_full == true subscribes the session, false unsubscribes it.
void IServerImpl::BaseInfoRequest(unsigned int baseID, unsigned int sessionID, bool full) {
    if (!g_Players.IsValid(sessionID)) return;
    PlayerSlot* player = &g_Players[sessionID];
    // A subscribe is honoured only for the base the player is in (raw compare, no
    // 0x3fffffff mask).
    if (full && baseID != player->GetCurrentBase()) return;

    // Retail tests the accessor's result (FUN_06d15650 returns a static's address, so
    // this never fails).
    if (GetBaseDB() == nullptr) return;
    GetBaseDB()->BaseInfo(sessionID, baseID, full);
}
// IServerImpl::LocationInfoRequest -- retail .text:06d17b40, then FUN_06d146e0. A room
// miss FDUMPs and returns.
void IServerImpl::LocationInfoRequest(unsigned int locationID, unsigned int sessionID, bool full) {
    if (!g_Players.IsValid(sessionID)) return;
    PlayerSlot* player = &g_Players[sessionID];
    // Unmasked compare.
    if (full && locationID != player->GetCurrentLocation()) return;

    if (GetBaseDB() == nullptr) return;
    GetBaseDB()->LocationInfo(sessionID, locationID, full);
}
// IServerImpl::GFObjSelect -- retail .text:06d45710. Slot indexed raw, no session
// validation at all.
void IServerImpl::GFObjSelect(unsigned int objectID, unsigned int sessionID) {
    unsigned int const currentBase = g_Players[sessionID].GetCurrentBase();
    if ((currentBase & 0x3fffffff) == 0) return;
    if (Universe::GetBase(currentBase) == nullptr) return;
    pub::Controller::BarCharacterSelectMessage selectEvent = { objectID, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::GF_OBJ_SELECT, &selectEvent);
}
// GFGoodVaporized -- retail .text:06d17c30: no session test; the struct's three dwords
// plus the session id go out as message 0x1e. The field semantics are unidentified.
void IServerImpl::GFGoodVaporized(const GFGoodVaporizedInfo& info, unsigned int sessionID) {
    pub::Controller::GoodVaporizedMessage msgData = { info.Field_0x00, info.Field_0x04,
                                                       info.Field_0x08, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::GF_GOOD_VAPORIZED, &msgData);
}
// Retail .text:06d45770 writes a BYTE at +8; bytes +9..+b stay unwritten.
void IServerImpl::MissionResponse(unsigned int offerID, unsigned long offerKind,
                                 unsigned char accepted, unsigned int sessionID) {
    pub::Controller::MissionResponseMessage message;
    message.kind = offerKind;
    message.offerID = offerID;
    message.accepted = accepted;
    message.playerID = sessionID;
    Server_ControllerDispatch(0, pub::Controller::Message::MISSION_RESPONSE, &message);
}
// TradeResponse -- retail .text:06d45840. No session or size test. Message 0x3f carries
// a TradeResponseInfo's members followed by the session id; the pad bytes after
// bFlag08 are never written.
void IServerImpl::TradeResponse(const unsigned char* data, int size, unsigned int sessionID) {
    MarshalBuffer buffer;
    buffer.UseReadBuffer(data, size);
    TradeResponseInfo info;
    info.Unmarshal(&buffer);

    struct TradeResponseMessage {
        int field00;                  // +0x00 TradeResponseInfo::Field00 copied in; no client builds the info, no
                                      // controller reads message 0x3f
        int field04;                  // +0x04 TradeResponseInfo::Field04 copied in; no client builds the info, no
                                      // controller reads message 0x3f
        bool flag08;                 // +0x08
        CGoodDescList offeredGoods;    // +0x0c
        CGoodDescList requestedGoods;  // +0x20
        unsigned int sessionID;       // +0x34
    };
    TradeResponseMessage message;
    message.field00 = info.GetField00();
    message.flag08 = info.GetFlag08();
    message.field04 = info.GetField04();
    message.offeredGoods = info.GetOfferedGoods();                     // appending operator=
    message.requestedGoods = info.GetRequestedGoods();
    message.sessionID = sessionID;
    Server_ControllerDispatch(0, pub::Controller::Message::TRADE_RESPONSE, &message);
}

// GFGoodBuy -- retail .text:06d17bb0: no session test; message 0x1c.
void IServerImpl::GFGoodBuy(const GFGoodBuyInfo& info, unsigned int sessionID) {
    pub::Controller::GoodBuyMessage msgData = { info.baseID, info.null04, info.goodID,
                                                 info.count, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::GF_GOOD_BUY, &msgData);
}
// GFGoodSell -- retail .text:06d17bf0: no session test; message 0x1d.
void IServerImpl::GFGoodSell(const GFGoodSellInfo& info, unsigned int sessionID) {
    pub::Controller::GoodSellMessage msgData = { info.baseID, info.goodID, info.count, sessionID };
    Server_ControllerDispatch(0, pub::Controller::Message::GF_GOOD_SELL, &msgData);
}

void IServerImpl::SaveGame(const CharacterID& charID, const wchar_t* description,
                  unsigned int sessionID) {
    // Retail .text:06d459d0: SP only, a live session, and NOT in a ship (no in-base
    // exception), then a tail call to FUN_06d4c800(slot, char_id, description, 0).
    if (!SinglePlayer()) return;
    PlayerSlot* p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    if ((p->GetShipObjectID() & 0x3fffffff) != 0) return;
    p->SaveGame(charID.m_Buffer, description, 0);
}
// MissionSaveB -- retail .text:06d45a30: SP only, a live session, then
// FUN_06d4c600(slot, mission_id) -- the mission id IS the save's descrip_strid.
void IServerImpl::MissionSaveB(unsigned int sessionID, unsigned long missionID) {
    if (!SinglePlayer()) return;
    PlayerSlot* p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    p->MissionSave((unsigned int)missionID);
}

// InterfaceItemUsed -- retail .text:06d457b0: no branch; message 0x21.
void IServerImpl::InterfaceItemUsed(unsigned int sessionID, unsigned int itemID) {
    pub::Controller::InterfaceItemUsedMessage msgData = { sessionID, itemID };
    Server_ControllerDispatch(0, pub::Controller::Message::INTERFACE_ITEM_USED, &msgData);
}
void IServerImpl::AbortMission(unsigned int sessionID, unsigned int missionID) {
    // Retail .text:06d45810.
    pub::Controller::AbortMissionMessage msgData = { sessionID, missionID };
    Server_ControllerDispatch(0, pub::Controller::Message::ABORT_MISSION, &msgData);
    g_ServerStats.abortMissionCount++;                  // .data:06d8f9b4
}
void IServerImpl::RTCDone(unsigned int sessionID, unsigned int rtcID) {
    pub::Controller::RTCDoneMessage msgData = { sessionID, rtcID };
    Server_ControllerDispatch(0, pub::Controller::Message::RTC_DONE, &msgData);
}

// ReqDifficultyScale -- retail .text:06d45a90: SP only; FUN_06d4ed40 clamps to
// [0.0, 2.0] and stores at player+0x3C4.
void IServerImpl::ReqDifficultyScale(float scale, unsigned int sessionID) {
    if (!SinglePlayer()) return;
    PlayerSlot* p = PlayerDB_GetPlayer(sessionID);
    if (!p) return;
    // The x87 tests are written as negations so a NaN goes the same way as in retail:
    // below, equal or unordered takes the 0.0f arm (.rdata:06d65188); not-below or
    // unordered then takes the 2.0f arm (.rdata:06d6b734).
    if (!(scale > 0.0f)) scale = 0.0f;
    if (!(scale < 2.0f)) scale = 2.0f;
    p->SetDifficultyScale(scale);
}
// Retail .text:06d453d0 ignores `this` and reads Players + 0x8 (PlayerDB::m_ServerID)
// through an immediate global address -- retail's IServerImpl embeds no PlayerDB.
unsigned int IServerImpl::GetServerID() { return g_Players.GetServerID(); }
// Retail .text:06d453e0 tail-jumps into CPlayerAccount::GetAccountNameSigChar on
// Players + 0x10.
const char* IServerImpl::GetServerSig() { return g_Players.GetServerSig(); }

// Slot 92: PushToServer -- a no-op in Server.dll (shared empty body 0x06ce1050).
// IServerImpl's own virtual, not an IServer override (IServer's table,
// .rdata:06d65d4c, stops at slot 91). The packet queue lives in rpclocal
// (IServerImpl::PushToServer 0x06d8f460).
void IServerImpl::PushToServer(CDAPacket* /*packet*/) {}

// Non-virtual export ?GetServerStats@IServerImpl@@QAEXAAUServerStats@@@Z, .text:06d45af0.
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
    outStats.playerCount = playerCount;
}

// Helpers local to this file.
namespace
{
    // FUN_06d448d0 -- reads [Freelancer] initial_world from freelancer.ini.
    void Server_ReadWorldINI(const char* configPath) {
        INIReader reader;
        if (!reader.Open(configPath, false)) return;
        while (reader.ReadHeader()) {
            if (!reader.IsHeader("Freelancer"))
                continue;
            while (reader.ReadValue()) {
                if (!reader.IsValue("initial_world"))
                    continue;
                // No null test on the returned pointer. Retail's copy is unbounded;
                // the port truncates at the buffer size. Retail stops reading once
                // found.
                const char* val = reader.GetValueString();
                strncpy_s(g_InitialWorldPath, sizeof(g_InitialWorldPath), val, _TRUNCATE);
                return;
            }
        }
    }

    // Server_LoadWorldState -- retail FUN_06d44ca0, called only from Startup in multiplayer.
    // The MP twin of Server_LoadSinglePlayerState over the initial_world file; the open result
    // is not tested.
    void Server_LoadWorldState() {
        // Retail builds the path in place (same buffer as dir and output); the
        // modern CRT's _makepath may pre-fill its output in debug builds, so the
        // dir half gets its own buffer. The resulting string is the same.
        char dataPath[0x104];
        DALib::g_Data->GetFileSysPath(dataPath, 0x104);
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

// DAT_06d88a80 -- see StarSystem.h. Initial value 1 (.data:06d88a80).
unsigned char g_AllowPvp = 1;

// Server_FormatTString256 -- retail FUN_06d5f040 (cdecl varargs). Only caller: the timer
// firing below. The vsprintf into the local buffer is unbounded, as in retail; the
// TString<256> assignment is inlined.
void Server_FormatTString256(FixedString<256>* out, char const* fmt, ...) {
    char local[0x100];
    va_list args;
    va_start(args, fmt);
    vsprintf(local, fmt, args);
    va_end(args);
    unsigned int len = (unsigned int)strlen(local);
    if (len >= 0x100)
        len = 0xff;
    memcpy(out->data, local, len);
    out->data[len] = '\0';
    out->length = len;
}

// `Server` -- retail export ordinal 524 (.data:06d8facc), UNDECORATED, so it is an
// extern "C" data symbol and cannot carry the G prefix. The one twelve-byte IServerImpl
// object, built by the inlined default ctor LAB_06d44740. FLServer.exe and
// RemoteClient.dll import it by name and call members on it directly; inside Server.dll
// retail calls through the global directly, the port's other TUs through
// GetServerInterface()/GetChatServerInterface() (same dynamic type, same member).
// Declared in src/include/Server/IServerImpl.h.
extern "C" SERVER_API IServerImpl g_Server;
IServerImpl g_Server;

extern "C" {
    // 0x06d44760
    SERVER_API IServer* __cdecl GetServerInterface() { return &g_Server; }
    // 0x06d44770 -- Server + 4, the IChatServer subobject (second base).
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
