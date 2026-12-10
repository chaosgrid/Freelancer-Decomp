// Helpers that one Server.dll source file defines and another calls. Not part of Server.dll's
// public headers (src/include), which FLServer.exe also includes.

#pragma once

#include "Server/Pub.h"
#include "Server/PlayerData.h"

struct PlayerData;
struct CEqObj;
class CSrvGameObject;
class RenderDisplayList;
class CRDLNode;

// FLChatServer.cpp
unsigned int MakeChatID(unsigned int id);
// Server.dll's own display-list append (shared with the cheat report).
void Server_RdlAppend(RenderDisplayList& rdl, const CRDLNode& node);
// The group-control chat channel, 0x00010004, which CPlayerGroup's senders in
// PlayerGroup.cpp use too.
extern const unsigned int GROUP_CHAT_SOURCE_ID;

// The 8-byte block CPlayerGroup's group-control senders send through
// IChatClient::SendCommonChatMsg: the message type and its ushort argument zero-extended.
struct GroupMsgPayload {
    unsigned int MsgType;
    unsigned int Param;
};

// ObjectLookup.cpp
void PlayerDB_LeaveSystem(PlayerData& slot, unsigned int sessionID);

// PlayerDB.cpp
void PlayerDB_LeaveBase(PlayerData& slot, unsigned int sessionID);

// PubReputation.cpp: the vibe-ID bitmap allocator PlayerData::SelectCharacter calls before
// Reputation::Vibe::Alloc.
void Server_VibeID_Alloc(unsigned int* outID);

// PlayerDB.cpp
unsigned short AccountNameFileXorKey();

// SrvMisc.cpp
namespace pub {
namespace SpaceObj {
void SpaceObj_BuildTransportLoadout(Archetype::CShipArchetype const* arch,
                                    SubObjectID::EquipIDMaker* idMaker,
                                    COwnerList<CargoDesc> const* cargo,
                                    EquipDescVector* out);
} // namespace SpaceObj
} // namespace pub

// IServerImpl.cpp
void Server_SaveSinglePlayerState(ISave* writer);

// The controller list (Dlls.cpp) and pub::SetTimer's body (PubMisc.cpp).
// Server_ControllerDispatch, pub::Controller::_SendMessage's dispatch
// core, is declared in Controller.h.
extern "C" int __cdecl Server_ControllerSetHeartbeat(unsigned int flid, float interval);
extern "C" int __cdecl Server_ControllerSetTimer(unsigned int flid, unsigned int timerID,
                                                 unsigned int userData, float timeout);
// Whether a flid names a live or pending controller.
extern "C" bool __cdecl Server_ControllerExists(const unsigned int& flid);
unsigned int Server_ControllerCreate(const char* dllPath, const char* instanceName, void* parms,
                                     unsigned int priority);
void Server_ControllerDestroy(unsigned int flid);

// dlls.cpp (Dlls.cpp): the client DLL and the controller list, driven by
// IServerImpl::Startup / Shutdown / Update.
IClient* Server_LoadClientDll(const char* modulePath);
void Server_FreeClientDll();
IChatClient* Server_GetLoadedChatClientInterface();
IClient* Server_GetLoadedClientInterface();
void Server_LoadInitialDlls(const char* iniPath);
void Server_ControllerCleanup();
void Server_TimerTick(float dt);
extern char g_DllPath[0x104]; // the path pub::DLLLoadLibrary loads from

// ObjectLookup.cpp
void Server_PlayerSubsystemInit(unsigned int maxPlayers, unsigned int allowPvp);
void Server_CleanupPhysics();
void Server_PhysicsUpdate(float dt);

// StarSys.cpp (StarSystem.cpp)
void Server_StepSystems(float dt);

// pubMisc.cpp (PubMisc.cpp)
void Server_TimerFiring(float dt);

// IServerImpl.cpp
void Server_FormatTString256(FixedString<256>* out, char const* fmt, ...);
// The IClient / IChatClient halves of rpclocal's Client object, set by IServerImpl::Startup:
// the interface the server talks back to the client through.
extern IClient* g_ClientInterface;
extern IChatClient* g_ChatClientInterface;
// The server clock: the running sum ElapseTime adds to and the base a loaded game sets.
extern double g_ElapsedTimeAccum;
extern double g_ServerTimeBase;
// The counter block IServerImpl::GetServerStats copies out.
extern ServerStats g_ServerStats;
// The single-player [Time] / feelings load.
void Server_LoadSinglePlayerState(INIReader& reader);
