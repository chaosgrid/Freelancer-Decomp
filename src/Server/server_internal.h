// Freelancer Decomp: a reimplementation of the Freelancer (2003) game client and engine,
// faithful to the behaviour of the original game.
// This file was reconstructed by reverse engineering the binaries of Freelancer 1.1,
// developed by Digital Anvil.
// Author: Giperion.

// server_internal.h -- helpers one Server.dll source file defines and another calls. Not
// part of Server.dll's public headers (src/include), which FLServer.exe also includes.
#pragma once

#include "../include/common_server.h"

struct PlayerData;
struct CEqObj;
class GameObject;
class RenderDisplayList;
class RDLNode;

// FLChatServer.cpp (server_chat.cpp)
unsigned int MakeChatId(unsigned int Id);
// FUN_06d1b1b0's port (shared with the cheat report).
void Server_RdlAppend(RenderDisplayList& Rdl, const RDLNode& Node);
// The group-control chat channel, 0x00010004 (.data:DAT_06d8f5dc), which CPlayerGroup's
// senders in server_classes.cpp use too.
extern const unsigned int GGroupChatSourceId;

// The 8-byte block FUN_06d190d0 sends through IChatClient::SendCommonChatMsg: the message
// type and its ushort argument zero-extended.
struct FGroupMsgPayload {
    unsigned int MsgType;
    unsigned int Param;
};

// ServerSpace.cpp (server_serverspace.cpp)
void PlayerDB_LeaveSystem(PlayerData& Slot, unsigned int SessionId);

// server_classes.cpp
void PlayerDB_LeaveBase(PlayerData& Slot, unsigned int SessionId);

// PlayerDB.cpp (server_playerdb.cpp)
unsigned short AccountNameFileXorKey();

// SrvMisc.cpp (server_srvmisc.cpp)
namespace pub {
namespace SpaceObj {
void SpaceObj_BuildTransportLoadout(Archetype::Ship const* Arch,
                                    SubObjectID::EquipIdMaker* IdMaker,
                                    OwnerList<CargoDesc> const* Cargo,
                                    EquipDescVector* Out);
} // namespace SpaceObj
} // namespace pub

// server_pub.cpp
void Server_SaveSinglePlayerState(ISave* Writer);

// The controller list (dlls.cpp, server_dlls.cpp) and pub::SetTimer's body (pubMisc.cpp,
// server_pubmisc.cpp). Server_ControllerDispatch, pub::Controller::_SendMessage's dispatch
// core, is declared in common_server_controller.h.
extern "C" int __cdecl Server_ControllerSetHeartbeat(unsigned int Flid, float Interval);
extern "C" int __cdecl Server_ControllerSetTimer(unsigned int Flid, unsigned int Param1,
                                                 unsigned int Param2, float Timeout);
// FUN_06d43820: is this FLID a live or pending controller.
extern "C" bool __cdecl Server_ControllerExists(const unsigned int& Flid);
unsigned int Server_ControllerCreate(const char* dll_path, const char* instance_name, void* parms,
                                     unsigned int priority);
void Server_ControllerDestroy(unsigned int flid);

// dlls.cpp (server_dlls.cpp): the client DLL and the controller list, driven by
// IServerImpl::Startup / Shutdown / Update.
IClient* Server_LoadClientDll(const char* module_path);
void Server_FreeClientDll();
IChatClient* Server_GetLoadedChatClientInterface();
IClient* Server_GetLoadedClientInterface();
void Server_LoadInitialDlls(const char* IniPath);
void Server_ControllerCleanup();
void Server_TimerTick(float dt);
extern char GDllPath[0x104]; // DAT_06d8f654, the path pub::DLL_LoadLibrary loads from

// ServerSpace.cpp (server_serverspace.cpp)
void Server_PlayerSubsystemInit(unsigned int max_players, unsigned int allow_pvp);
void Server_CleanupPhysics();
void Server_PhysicsUpdate(float dt);

// StarSys.cpp (server_starsys.cpp)
void Server_StepSystems(float dt);

// pubMisc.cpp (server_pubmisc.cpp)
void Server_TimerFiring(float dt);

// IServerImpl.cpp
PlayerSlot* GetPlayerBySession(unsigned int session_id);
void Server_FormatTString256(TString<256>* Out, char const* Fmt, ...);
// The IClient / IChatClient halves of rpclocal's Client object (.data:DAT_06d8fb14 /
// DAT_06d8fb18), set by IServerImpl::Startup: the interface the server talks back to the
// client through.
extern IClient* g_pClientInterface;
extern IChatClient* g_pChatClientInterface;
// The server clock: the running sum ElapseTime adds to (DAT_06d8fb28) and the base a loaded
// game sets (DAT_06d8fb20).
extern double g_ElapsedTimeAccum;
extern double GServerTimeBase;
// The counter block IServerImpl::GetServerStats copies out (.data:06d8f998).
extern ServerStats GServerStats;
// The single-player [Time] / feelings load (FUN_06d44810).
void Server_LoadSinglePlayerState(INI_Reader& Reader);
