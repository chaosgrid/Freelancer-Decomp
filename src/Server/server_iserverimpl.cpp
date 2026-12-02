// The non-space half of IServerImpl, the interface the network layer calls into the
// server: Startup, Shutdown, Update and ElapseTime, login and connection handling, character
// select, create and delete, base and location enter and exit, goods buy and sell, equipment
// and cash requests, and save game. Also StarSystem::ProcessCollisions.
//
// The class is declared in server_iserverimpl.h; the in-space requests are in
// server_iservers.cpp.
//
// Retail: Server.dll, class IServerImpl.

#include "../include/server_pub.h"
#include "../include/server_iserverimpl.h"   // IServerImpl, Server
#include "../include/server_gameobject.h"
#include "../include/common_dataconfig.h" // DataConfig::startup / shutdown
#include "../include/common_timing.h" // Timing::Delta
#include "../include/common_id.h"
#include "../include/common_ini.h"
#include "../include/common_goods.h"
#include "../include/common_universe.h"
#include "../include/server_playerdata.h"
#include "../include/server_characterset.h" // CharacterSet (CharacterInfoReq)
#include "../include/common_misc.h"      // safe_strcpy (CharacterSelect key)
#include "../include/server_controller.h"
#include "../include/server_sysdb.h"
#include "../include/server_basedb.h"
#include "../include/rpc_iclient.h"
#include "../include/rpc_iclient_args.h" // ServerSetReputationInfo / ServerCharSelectVerifiedInfo
#include "../include/DALib.h"           // DALib::g_Data (FUN_06d44ca0)
#include "../include/readfile.h"        // IFileSystem::GetFileSysPath (+0x84)
#include "../include/common_physys.h"
#include "../include/common_casteroid.h"   // CmnAsteroid::Update
#include "../include/common_animdb.h"     // AnimDB::Update (FUN_06d10320)
#include "server_internal.h"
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

// .data:06d8fb14 -- accessed by SendGroupID/SendSystemID in server_playerdb.cpp
IClient* g_ClientInterface = nullptr;
// .data:06d8fb18 -- the IChatClient half of rpclocal's Client object; CPlayerGroup's
// group/chat senders call its single slot (see server_playergroup.cpp). Nothing in retail
// writes it after Startup, so it outlives Shutdown with its stale value.
IChatClient* g_ChatClientInterface = nullptr;
// Retail's server clock is TWO doubles plus the Delta at .data:06d8f970: FUN_06d447b0
// returns DAT_06d8fb28 + DAT_06d8fb20. g_ElapsedTimeAccum (DAT_06d8fb28) is the running sum
// ElapseTime adds read_dt() into, never reset; g_ServerTimeBase (DAT_06d8fb20) is the base a
// loaded game or world file sets (FUN_06d44810, FUN_06d44ca0) and Startup zeroes.
static Timing::Delta g_TimingDelta;
double g_ElapsedTimeAccum = 0.0;
double g_ServerTimeBase = 0.0;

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
// it; Login bumps +0x04 / +0x0c, PlayerDB::logout +0x08 (server_playerdb.cpp),
// AbortMission +0x1c, EqObj::destroy +0x10 (.text:06ce825f).
ServerStats g_ServerStats = {};
// .data:DAT_06d8f9c8 -- [Freelancer] initial_world. Read also by
// PlayerDB::create_restart_file, hence external linkage.
char g_InitialWorldPath[260] = {0};

static void Server_ReadWorldINI(const char* configPath);
static void Server_LoadWorldState();

PlayerSlot* GetPlayerBySession(unsigned int sessionID) {
    return PlayerDB_GetPlayer(sessionID);
}

// IServerImpl and the exported object `Server` (ordinal 524) are declared in
// src/include/server_iserverimpl.h; `Server` is defined at the end of this file.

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
        // DataConfig::startup returns 0 on success (common_dataconfig.cpp keeps that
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
        if ((g_Players[sessionID].m_CurrentLocation & 0x3fffffff) != 0) {
            g_Server.LocationInfoRequest(g_Players[sessionID].m_CurrentLocation, sessionID, false);
            g_Server.LocationExit(g_Players[sessionID].m_CurrentLocation, sessionID);
        }
        if ((g_Players[sessionID].m_CurrentBase & 0x3fffffff) != 0) {
            g_Server.BaseInfoRequest(g_Players[sessionID].m_CurrentBase, sessionID, false);
            g_Server.BaseExit(g_Players[sessionID].m_CurrentBase, sessionID);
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
            PlayerSlot* player = GetPlayerBySession(sessionID);
            if (player && player->m_ClientID != 0) return;
        }
        unsigned char result = g_Players.Login(info, sessionID);
        if (result == LOGIN_ACCEPTED) Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGIN, &sessionID);
        // IClient slot 12, FLPACKET_SERVER_LOGINRESPONSE; the status byte travels by reference.
        g_ClientInterface->SendServerLoginResponse(sessionID, result);
        // Retail reads back the stored login result here (Ghidra shows it as the high byte of
        // param_2).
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

        // The worker FUN_06d4a5d0 (server_playerdb.cpp); a miss or a failed load ends here.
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
        info.vibeHandle = slot.m_RepVibe;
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
            g_ClientInterface->SendServerSetReputation(active->m_ClientID, info);
        }

        unsigned int enterEvent[7];
        enterEvent[0] = slot.m_SystemID;
        enterEvent[1] = 0;
        enterEvent[2] = sessionID;
        enterEvent[3] = 0;
        enterEvent[4] = 0;
        enterEvent[5] = 0;
        enterEvent[6] = 0;
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_ENTER, enterEvent);

        // +0x04 is unwritten in retail; the time is FUN_06d447b0's sum.
        ServerCharSelectVerifiedInfo verified;
        verified.vibeHandle = info.vibeHandle;
        verified.Unused_0x04 = 0;
        verified.serverTime = g_ElapsedTimeAccum + g_ServerTimeBase;
        g_ClientInterface->SendServerCharSelectVerified(sessionID, verified);

        // The result code is not tested.
        int affiliationVibe = slot.m_RepVibe;
        unsigned int affiliation = NO_AFFILIATION;
        ::Reputation::Vibe::GetAffiliation(affiliationVibe, affiliation, false);

        g_ClientInterface->SendServerMiscObjUpdateAffiliation(sessionID, slot.m_ShipObjectID, affiliation);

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

        // FUN_06d49f60, result ignored (server_playerdb.cpp).
        player->DestroyCharacter(charID, sessionID);

        CharacterInfoReq(sessionID, false);
    }

void IServerImpl::CharacterSkipAutosave(unsigned int sessionID) {
        // Retail .text:06d45380: PlayerDB::is_valid inlined, then FUN_06d4c5f0(slot).
        PlayerSlot* p = GetPlayerBySession(sessionID);
        if (!p) return;
        p->SkipNextAutosave();
    }

    // The in-base request family, .text:06d17300 .. 06d1761b. Every member but
    // ReqHullStatus gates on `SinglePlayer() || m_EnteredBaseID != 0` (+0x3F4, an UNMASKED
    // dword test, the base BaseEnter wrote) on a slot indexed RAW -- no PlayerDB::is_valid,
    // no client-id test.

    // ReqShipArch -- retail .text:06d17300; FUN_06d4ec10 is PlayerData::SetShipArch.
void IServerImpl::ReqShipArch(unsigned int archID, unsigned int sessionID) {
        if (!SinglePlayer() && g_Players[sessionID].m_EnteredBaseID == 0) return;
        g_Players[sessionID].SetShipArch(archID);
    }
    // ReqHullStatus -- retail .text:06d17340, the one member of the family that validates
    // the session first. The x87 clamp keeps NaN (only a true `< 0` is zeroed).
    // FUN_06d4ed10 is PlayerData::SetRelativeHealth.
void IServerImpl::ReqHullStatus(float hullStatus, unsigned int sessionID) {
        if (!g_Players.IsValid(sessionID)) return;
        if (!SinglePlayer() && g_Players[sessionID].m_EnteredBaseID == 0) return;
        if ((g_Players[sessionID].m_CurrentBase & 0x3fffffff) == 0) return;
        if (hullStatus < 0.0f) hullStatus = 0.0f;
        g_Players[sessionID].SetRelativeHealth(hullStatus, true);
    }
    // ReqCollisionGroups -- retail .text:06d173e0; FUN_06d4f320.
void IServerImpl::ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, unsigned int sessionID) {
        if (!SinglePlayer() && g_Players[sessionID].m_EnteredBaseID == 0) return;
        g_Players[sessionID].SetCollisionGroups(groups);
    }
    // ReqEquipment -- retail .text:06d17420; FUN_06d4eeb0.
void IServerImpl::ReqEquipment(const EquipDescList& equipment, unsigned int sessionID) {
        if (!SinglePlayer() && g_Players[sessionID].m_EnteredBaseID == 0) return;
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
        if (!SinglePlayer() && g_Players[sessionID].m_EnteredBaseID == 0) return;
        CacheString hp;
        hp.m_Value = StringAlloc(hardpoint, false);
        g_Players[sessionID].AddEquipment(archID, hp, count, health, mounted,
                                          /*bMission*/false, /*bNotify*/true);
    }
    // ReqRemoveItem -- retail .text:06d174e0, tail call to FUN_06d4f100 with bNotify = 0:
    // no IClient slot 27, the client asked for the removal and already knows.
void IServerImpl::ReqRemoveItem(unsigned short equipID, int count, unsigned int sessionID) {
        if (!SinglePlayer() && g_Players[sessionID].m_EnteredBaseID == 0) return;
        g_Players[sessionID].RemoveEquipment(equipID, count, /*bNotify*/false);
    }
    // ReqModifyItem -- retail .text:06d17530; FUN_06d4f170 takes six stack dwords but reads
    // five, so the port drops the trailing literal 0.
void IServerImpl::ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health,
                       unsigned char mounted, unsigned int sessionID) {
        if (!SinglePlayer() && g_Players[sessionID].m_EnteredBaseID == 0) return;
        CacheString hp;
        hp.m_Value = StringAlloc(hardpoint, false);
        g_Players[sessionID].ModifyEquipment(equipID, hp, count, health, mounted);
    }

void IServerImpl::ReqSetCash(int cash, unsigned int sessionID) {
        // Retail .text:06d175a0: the in-base gate, then FUN_06d4f480 (PlayerData::SetCash).
        // Cash is an int (?ReqSetCash@...@@UAEXHI@Z).
        if (!SinglePlayer() && g_Players[sessionID].m_EnteredBaseID == 0) return;
        g_Players[sessionID].SetCash(cash);
    }

void IServerImpl::ReqChangeCash(int delta, unsigned int sessionID) {
        // Retail .text:06d175e0: the in-base gate, then FUN_06d4f4e0(delta, false) --
        // PlayerData::AdjustCash without the +0x320 total.
        if (!SinglePlayer() && g_Players[sessionID].m_EnteredBaseID == 0) return;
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
        if ((slot.m_EnteredBaseID & 0x3fffffff) != 0) return;

        unsigned int const exitedBase = slot.m_ExitedBaseID;
        Universe::IBase const* base = Universe::GetBase(baseID);
        if (base == nullptr) return;

        if (exitedBase != 0 && baseID != 0 && exitedBase != baseID) {
            unsigned int const oldSystem = slot.m_SystemID;
            unsigned int const newSystem = base->m_SystemID;   // IBase vtable +0x10
            unsigned int leaveEvent[3] = { oldSystem, newSystem, sessionID };
            Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, leaveEvent);
            slot.m_SystemID = newSystem;
            unsigned int enterEvent[7] = { newSystem, oldSystem, sessionID, 0, 0, 0, 0 };
            Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_ENTER, enterEvent);
        }

        slot.m_CurrentBase = baseID;
        slot.m_LastBaseID = baseID;
        slot.m_EnteredBaseID = baseID;

        GetBaseDB()->LoadBase(sessionID, baseID);   // FUN_06d14230

        unsigned int baseEvent[2] = { baseID, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::BASE_ENTER, baseEvent);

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
        if ((g_Players[sessionID].m_EnteredBaseID & 0x3fffffff) == 0) {
            g_Players[sessionID].SendClientNullPacket();
            return;
        }
        if (baseID != g_Players[sessionID].m_EnteredBaseID) {
            g_Players[sessionID].SendClientNullPacket();
            return;
        }
        if ((g_Players[sessionID].m_CurrentLocation & 0x3fffffff) != 0) {
            LocationInfoRequest(g_Players[sessionID].m_CurrentLocation, sessionID, false);
            LocationExit(g_Players[sessionID].m_CurrentLocation, sessionID);
        }

        unsigned int exitEvent[2] = { baseID, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::BASE_EXIT, exitEvent);
        GetBaseDB()->UnloadBase(sessionID, baseID);   // FUN_06d142c0
        g_Players[sessionID].AutoSave();

        g_Players[sessionID].m_ExitedBaseID = g_Players[sessionID].m_CurrentBase;
        g_Players[sessionID].m_CurrentBase = 0;
        g_Players[sessionID].m_EnteredBaseID = 0;
    }

    // IServerImpl::LocationEnter -- retail .text:06d17970. A FindLocation miss FDUMPs
    // inside BaseDB.
void IServerImpl::LocationEnter(unsigned int locationID, unsigned int sessionID) {
        if (!g_Players.IsValid(sessionID)) return;
        if ((g_Players[sessionID].m_CurrentLocation & 0x3fffffff) != 0) return;
        if ((g_Players[sessionID].m_CurrentBase & 0x3fffffff) == 0) return;
        if (GetBaseDB()->FindLocation(locationID) == nullptr) return;
        g_Players[sessionID].m_CurrentLocation = locationID;
        GetBaseDB()->EnterLocation(sessionID, locationID);
        unsigned int roomEvent[2] = { locationID, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::LOCATION_ENTER, roomEvent);
    }

    // IServerImpl::LocationExit -- retail .text:06d17a10 (BaseExit inlines it). The id is
    // compared raw. BaseDB::ExitLocation tears down the NPC characters; the content
    // unsubscribe is LocationInfoRequest(.., false)'s job.
void IServerImpl::LocationExit(unsigned int locationID, unsigned int sessionID) {
        if (!g_Players.IsValid(sessionID)) return;
        if ((g_Players[sessionID].m_CurrentBase & 0x3fffffff) == 0 ||
            (g_Players[sessionID].m_CurrentLocation & 0x3fffffff) == 0 ||
            g_Players[sessionID].m_CurrentLocation != locationID) {
            g_Players[sessionID].SendClientNullPacket();
            return;
        }
        unsigned int roomEvent[2] = { locationID, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::LOCATION_EXIT, roomEvent);
        GetBaseDB()->ExitLocation(sessionID, locationID);   // FUN_06d143e0
        g_Players[sessionID].m_CurrentLocation = 0;
    }

    // IServerImpl::BaseInfoRequest -- retail .text:06d17ad0, then FUN_06d14570.
    // b_full == true subscribes the session, false unsubscribes it.
void IServerImpl::BaseInfoRequest(unsigned int baseID, unsigned int sessionID, bool full) {
        if (!g_Players.IsValid(sessionID)) return;
        PlayerSlot* player = &g_Players[sessionID];
        // A subscribe is honoured only for the base the player is in (raw compare, no
        // 0x3fffffff mask).
        if (full && baseID != player->m_CurrentBase) return;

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
        if (full && locationID != player->m_CurrentLocation) return;

        if (GetBaseDB() == nullptr) return;
        GetBaseDB()->LocationInfo(sessionID, locationID, full);
    }
    // IServerImpl::GFObjSelect -- retail .text:06d45710. Slot indexed raw, no session
    // validation at all.
void IServerImpl::GFObjSelect(unsigned int objectID, unsigned int sessionID) {
        unsigned int const currentBase = g_Players[sessionID].m_CurrentBase;
        if ((currentBase & 0x3fffffff) == 0) return;
        if (Universe::GetBase(currentBase) == nullptr) return;
        unsigned int selectEvent[2] = { objectID, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::GF_OBJ_SELECT, selectEvent);
    }
    // GFGoodVaporized -- retail .text:06d17c30: no session test; the struct's three dwords
    // plus the session id go out as message 0x1e. The field semantics are unidentified.
void IServerImpl::GFGoodVaporized(const GFGoodVaporizedInfo& info, unsigned int sessionID) {
        unsigned int msgData[4] = { info.Field_0x00, info.Field_0x04, info.Field_0x08, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::GF_GOOD_VAPORIZED, msgData);
    }
// Retail .text:06d45770 writes a BYTE at +8; bytes +9..+b stay unwritten.
void IServerImpl::MissionResponse(unsigned int offerID, unsigned long offerKind,
                                 unsigned char accepted, unsigned int sessionID) {
    struct MissionResponseMessage {
        unsigned int offerID;
        unsigned long offerKind;
        unsigned char accepted;
        unsigned char padding[3];
        unsigned int sessionID;
    };
    static_assert(sizeof(MissionResponseMessage) == 0x10, "MissionResponse message size");
    MissionResponseMessage message;
    message.offerKind = offerKind;
    message.offerID = offerID;
    message.accepted = accepted;
    message.sessionID = sessionID;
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
        message.field00 = info.m_Field00;
        message.flag08 = info.m_Flag08;
        message.field04 = info.m_Field04;
        message.offeredGoods = info.m_OfferedGoods;                     // appending operator=
        message.requestedGoods = info.m_RequestedGoods;
        message.sessionID = sessionID;
        Server_ControllerDispatch(0, pub::Controller::Message::TRADE_RESPONSE, &message);
    }

    // GFGoodBuy -- retail .text:06d17bb0: no session test; message 0x1c.
void IServerImpl::GFGoodBuy(const GFGoodBuyInfo& info, unsigned int sessionID) {
        unsigned int msgData[5] = { info.baseID, info.null04, info.goodID,
                                     info.count, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::GF_GOOD_BUY, msgData);
    }
    // GFGoodSell -- retail .text:06d17bf0: no session test; message 0x1d.
void IServerImpl::GFGoodSell(const GFGoodSellInfo& info, unsigned int sessionID) {
        unsigned int msgData[4] = { info.baseID, info.goodID, info.count, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::GF_GOOD_SELL, msgData);
    }

void IServerImpl::SaveGame(const CharacterID& charID, const wchar_t* description,
                  unsigned int sessionID) {
        // Retail .text:06d459d0: SP only, a live session, and NOT in a ship (no in-base
        // exception), then a tail call to FUN_06d4c800(slot, char_id, description, 0).
        if (!SinglePlayer()) return;
        PlayerSlot* p = GetPlayerBySession(sessionID);
        if (!p) return;
        if ((p->m_ShipObjectID & 0x3fffffff) != 0) return;
        p->SaveGame(charID.m_Buffer, description, 0);
    }
    // MissionSaveB -- retail .text:06d45a30: SP only, a live session, then
    // FUN_06d4c600(slot, mission_id) -- the mission id IS the save's descrip_strid.
void IServerImpl::MissionSaveB(unsigned int sessionID, unsigned long missionID) {
        if (!SinglePlayer()) return;
        unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
        if (sessionID == 0 || (sessionID - 1) >= maxPlayers) return;
        PlayerSlot* p = GetPlayerBySession(sessionID);
        if (!p) return;
        p->MissionSave((unsigned int)missionID);
    }

    // InterfaceItemUsed -- retail .text:06d457b0: no branch; message 0x21.
void IServerImpl::InterfaceItemUsed(unsigned int sessionID, unsigned int itemID) {
        unsigned int msgData[2] = { sessionID, itemID };
        Server_ControllerDispatch(0, pub::Controller::Message::INTERFACE_ITEM_USED, msgData);
    }
void IServerImpl::AbortMission(unsigned int sessionID, unsigned int missionID) {
        // Retail .text:06d45810.
        unsigned int msgData[2] = { sessionID, missionID };
        Server_ControllerDispatch(0, pub::Controller::Message::ABORT_MISSION, msgData);
        g_ServerStats.abortMissionCount++;                  // .data:06d8f9b4
    }
void IServerImpl::RTCDone(unsigned int sessionID, unsigned int rtcID) {
        unsigned int msgData[2] = { sessionID, rtcID };
        Server_ControllerDispatch(0, pub::Controller::Message::RTC_DONE, msgData);
    }

    // ReqDifficultyScale -- retail .text:06d45a90: SP only; FUN_06d4ed40 clamps to
    // [0.0, 2.0] and stores at player+0x3C4.
void IServerImpl::ReqDifficultyScale(float scale, unsigned int sessionID) {
        if (!SinglePlayer()) return;
        unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
        if (sessionID == 0 || (sessionID - 1) >= maxPlayers) return;
        PlayerSlot* p = GetPlayerBySession(sessionID);
        if (!p) return;
        // The x87 tests are written as negations so a NaN goes the same way as in retail:
        // below, equal or unordered takes the 0.0f arm (.rdata:06d65188); not-below or
        // unordered then takes the 2.0f arm (.rdata:06d6b734).
        if (!(scale > 0.0f)) scale = 0.0f;
        if (!(scale < 2.0f)) scale = 2.0f;
        p->m_DifficultyScale = scale;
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

// FUN_06d448d0 -- reads [Freelancer] initial_world from freelancer.ini.
static void Server_ReadWorldINI(const char* configPath) {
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
static void Server_LoadWorldState() {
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

// SysDB -- per-system state. The table is the exported SysDB::SysMap (server_sysdb.h /
// server_starsys.cpp).
static_assert(sizeof(CStarSystem) == 0x100, "CStarSystem must stay 0x100 — SysDB memset/map");

// DAT_06d88a80 -- see server_sysdb.h. Initial value 1 (.data:06d88a80).
unsigned char g_AllowPvp = 1;

// FUN_06ce3360 (thiscall on the StarSystem; the name is the port's). One side of a PhySys
// collision -> the GameObject wrapper and the sub-object it was hit on. Only caller:
// StarSystem::ProcessCollisions.
void CStarSystem::ResolveCollisionSide(CObject* part, unsigned int partID, CSrvGameObject** outObj,
                                        unsigned short* outSubObjID)
{
    *outObj = nullptr;
    *outSubObjID = SUBOBJ_ID_NONE;

    // The wrapper of the part's root object.
    CSrvGameObject* found = nullptr;
    CObject* const root = GetRoot(part);
    if (root != nullptr)
    {
        unsigned int const classValue = (unsigned int)root->m_ObjectClass;
        if ((classValue & CObject::CLASS_SIMPLE) == CObject::CLASS_SIMPLE)
        {
            if ((classValue & CObject::CLASS_BEAM) != CObject::CLASS_BEAM)
            {
                found = FindObject(static_cast<CSimple*>(root)->m_ID);   // FUN_06d0c840
            }
            else
            {
                // A beam: node->Data read without a null test, the first whose cobject()
                // is the collided part itself (not the root).
                SystemListNode* node = nullptr;
                while (m_Beams.Traverse(node, true))
                {
                    CSrvGameObject* const data = node->data;
                    if (data->Cobject() == part)
                    {
                        found = data;
                        break;
                    }
                }
            }
        }
    }

    *outObj = found;
    if (found == nullptr)
        return;

    // Anything but a CEqObj was hit on its root.
    CObject* const obj = found->m_Object;
    if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
    {
        *outSubObjID = SUBOBJ_ID_ROOT;
        return;
    }

    // CObject::part_to_inst inlined on the PART; -1 falls back to its own engine instance.
    long inst = part->PartToInst(partID);
    if (inst == -1)
        inst = part->m_EngineInstanceID;

    CEqObj* const eq = static_cast<CEqObj*>(obj);
    unsigned short const subObjID = eq->InstToSubobjID(inst);
    *outSubObjID = subObjID;

    if (SubObjectID::IsShieldEquipID(subObjID))
        return;

    // A functioning shield takes the hit instead.
    CEShield* const shield = CEShield::Cast(eq->m_EquipManager.FindFirst(EQUIP_TYPE_SHIELD));
    if (shield == nullptr)
        return;
    if (!shield->IsFunctioning())
        return;
    *outSubObjID = shield->m_ID;
}

// FUN_06ce34d0 (thiscall on the StarSystem; the name is the port's). The system's collision
// pass: PhySys::GenerateCollisions once per beam, then every event PhySys::GetCollisions
// returns for this system is resolved on both sides and delivered to both wrappers'
// OnCollision. Only caller: the multiplayer tail of StarSystem::update.
void CStarSystem::ProcessCollisions()
{
    // A node that does not make a CBeam passes null.
    SystemListNode* node = nullptr;
    while (m_Beams.Traverse(node, true))
    {
        CBeam* beam = nullptr;
        CSrvGameObject* const data = node->data;
        if (data != nullptr)
        {
            CObject* const beamObject = data->m_Object;
            if (beamObject != nullptr && IsObjectClass(beamObject, CObject::CLASS_BEAM))
                beam = static_cast<CBeam*>(beamObject);
        }
        PhySys::GenerateCollisions(beam);
    }

    PhySys::CollisionEvent const* begin = nullptr;
    PhySys::CollisionEvent const* end = nullptr;
    PhySys::GetCollisions(m_SystemInfo->m_NicknameID, begin, end);

    // Retail takes the next element before the dispatch and compares the end after it.
    for (PhySys::CollisionEvent const* event = begin; event != end; ++event)
    {
        CSrvGameObject* objA = nullptr;
        unsigned short subA = 0;
        ResolveCollisionSide(event->objectA, event->partIDA, &objA, &subA);
        if (objA == nullptr)
            continue;

        CSrvGameObject* objB = nullptr;
        unsigned short subB = 0;
        ResolveCollisionSide(event->objectB, event->partIDB, &objB, &subB);
        if (objB == nullptr)
            continue;

        // The two pad words are never written by retail (stack contents); the port stores 0.
        CollisionEvent hitA;
        hitA.subObjID = subA;
        hitA.Pad02 = 0;
        hitA.other = objB;
        hitA.otherSubObjID = subB;
        hitA.Pad0a = 0;
        hitA.point = event->point;
        hitA.surfaceNormal = event->surfaceNormal;
        hitA.relativeVelocity = event->relativeVelocity;
        objA->OnCollision(hitA);

        // Side B: the partners swapped, the point shared, both vectors negated.
        CollisionEvent hitB;
        hitB.subObjID = subB;
        hitB.Pad02 = 0;
        hitB.other = objA;
        hitB.otherSubObjID = subA;
        hitB.Pad0a = 0;
        hitB.point = event->point;
        hitB.surfaceNormal.x = -event->surfaceNormal.x;
        hitB.surfaceNormal.y = -event->surfaceNormal.y;
        hitB.surfaceNormal.z = -event->surfaceNormal.z;
        hitB.relativeVelocity.x = -event->relativeVelocity.x;
        hitB.relativeVelocity.y = -event->relativeVelocity.y;
        hitB.relativeVelocity.z = -event->relativeVelocity.z;
        objB->OnCollision(hitB);
    }
}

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
// Declared in src/include/server_iserverimpl.h.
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

static HMODULE g_Instance = nullptr;

BOOL WINAPI DllMain(HMODULE module, DWORD fdwReason, LPVOID reserved) {
    if (fdwReason == DLL_PROCESS_ATTACH) { g_Instance = module; DisableThreadLibraryCalls(module); }
    return TRUE;
}
