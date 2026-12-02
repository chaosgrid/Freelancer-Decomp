// Helpers that one Server.dll source file defines and another calls. Not part of Server.dll's
// public headers (src/include), which FLServer.exe also includes.

#pragma once

#include "../include/server_pub.h"

struct PlayerData;
struct CEqObj;
class CSrvGameObject;
class RenderDisplayList;
class CRDLNode;

// FLChatServer.cpp (server_chat.cpp)
unsigned int MakeChatID(unsigned int id);
// FUN_06d1b1b0's port (shared with the cheat report).
void Server_RdlAppend(RenderDisplayList& rdl, const CRDLNode& node);
// The group-control chat channel, 0x00010004 (.data:DAT_06d8f5dc), which CPlayerGroup's
// senders in server_playergroup.cpp use too.
extern const unsigned int GROUP_CHAT_SOURCE_ID;

// The 8-byte block FUN_06d190d0 sends through IChatClient::SendCommonChatMsg: the message
// type and its ushort argument zero-extended.
struct GroupMsgPayload {
    unsigned int msgType;
    unsigned int param;
};

// ServerSpace.cpp (server_serverspace.cpp)
void PlayerDB_LeaveSystem(PlayerData& slot, unsigned int sessionID);

// server_account.cpp
void PlayerDB_LeaveBase(PlayerData& slot, unsigned int sessionID);

// server_pubrep.cpp. Retail FUN_06d45b60 -- the vibe-id bitmap allocator
// FUN_06d4a5d0 calls before Reputation::Vibe::Alloc (.text:06d4ace3).
void Server_VibeID_Alloc(unsigned int* outID);

// PlayerDB.cpp (server_playerdb.cpp)
unsigned short AccountNameFileXorKey();

// SrvMisc.cpp (server_srvmisc.cpp)
namespace pub {
namespace SpaceObj {
void SpaceObj_BuildTransportLoadout(Archetype::CShipArchetype const* arch,
                                    SubObjectID::EquipIDMaker* idMaker,
                                    COwnerList<CargoDesc> const* cargo,
                                    EquipDescVector* out);
} // namespace SpaceObj
} // namespace pub

// server_pub.cpp
void Server_SaveSinglePlayerState(ISave* writer);

// The controller list (dlls.cpp, server_dlls.cpp) and pub::SetTimer's body (pubMisc.cpp,
// server_pubmisc.cpp). Server_ControllerDispatch, pub::Controller::_SendMessage's dispatch
// core, is declared in server_controller.h.
extern "C" int __cdecl Server_ControllerSetHeartbeat(unsigned int flid, float interval);
extern "C" int __cdecl Server_ControllerSetTimer(unsigned int flid, unsigned int param1,
                                                 unsigned int param2, float timeout);
// FUN_06d43820: is this flid a live or pending controller.
extern "C" bool __cdecl Server_ControllerExists(const unsigned int& flid);
unsigned int Server_ControllerCreate(const char* dllPath, const char* instanceName, void* parms,
                                     unsigned int priority);
void Server_ControllerDestroy(unsigned int flid);

// dlls.cpp (server_dlls.cpp): the client DLL and the controller list, driven by
// IServerImpl::Startup / Shutdown / Update.
IClient* Server_LoadClientDll(const char* modulePath);
void Server_FreeClientDll();
IChatClient* Server_GetLoadedChatClientInterface();
IClient* Server_GetLoadedClientInterface();
void Server_LoadInitialDlls(const char* iniPath);
void Server_ControllerCleanup();
void Server_TimerTick(float dt);
extern char g_DllPath[0x104]; // DAT_06d8f654, the path pub::DLL_LoadLibrary loads from

// ServerSpace.cpp (server_serverspace.cpp)
void Server_PlayerSubsystemInit(unsigned int maxPlayers, unsigned int allowPvp);
void Server_CleanupPhysics();
void Server_PhysicsUpdate(float dt);

// StarSys.cpp (server_starsys.cpp)
void Server_StepSystems(float dt);

// pubMisc.cpp (server_pubmisc.cpp)
void Server_TimerFiring(float dt);

// server_iserverimpl.cpp
PlayerSlot* GetPlayerBySession(unsigned int sessionID);
void Server_FormatTString256(FixedString<256>* out, char const* fmt, ...);
// The IClient / IChatClient halves of rpclocal's Client object (.data:DAT_06d8fb14 /
// DAT_06d8fb18), set by IServerImpl::Startup: the interface the server talks back to the
// client through.
extern IClient* g_ClientInterface;
extern IChatClient* g_ChatClientInterface;
// The server clock: the running sum ElapseTime adds to (DAT_06d8fb28) and the base a loaded
// game sets (DAT_06d8fb20).
extern double g_ElapsedTimeAccum;
extern double g_ServerTimeBase;
// The counter block IServerImpl::GetServerStats copies out (.data:06d8f998).
extern ServerStats g_ServerStats;
// The single-player [Time] / feelings load (FUN_06d44810).
void Server_LoadSinglePlayerState(INIReader& reader);
