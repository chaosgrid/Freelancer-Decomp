// Loading of the server module (Server.dll, or the DLL that [Freelancer] local_server names),
// getting its IServer and IChatServer interfaces, starting and shutting down the connection, and
// the local server tick.
//
// The functions are described in ServerConnect.h.
//
// Retail: freelancer.exe, network\ServerConnect.cpp.

#include "ServerConnect.h"

#include "NeuroNet/Chat/ChatInit.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Server/IServerTypes.h"
#include "Common/CmnMisc.h"
#include "ConnectFlow.h"
#include "DACOM/DACOM.h"
#include "Core/FrameTimer.h"
#include "LoginMgr.h"
#include "Interface/Pages/MenuNavState.h"
#include "Space/PlayerSpawn.h"

#include <string.h>
#include <windows.h>

IServer* g_Server = nullptr;
IChatServer* g_ChatServer = nullptr;

// "Server.dll", overwritten (at most 31 characters) by [Freelancer] local_server in
// CLoginMgr::LoadConfig.
char g_LocalServerDll[32] = "Server.dll";

// Types and helpers local to this file.
namespace
{
    HMODULE g_ServerModule = nullptr;
    IServer* g_LoadedServer = nullptr;
    IChatServer* g_LoadedChatServer = nullptr;

    typedef IServer*(__cdecl* GetServerInterfaceFn)();
    typedef IChatServer*(__cdecl* GetChatServerInterfaceFn)();

    // Whether the menu has an intro mode request pending.
    // Retail: 0x00564b00
    bool IsIntroModeRequested()
    {
        return MenuNavGetIntroModeRequest() != INTRO_MODE_NONE;
    }
} // namespace

// Neither GetProcAddress result is tested.
// Retail: 0x005b6f40
IServer* LoadServerModule(char const* dllName)
{
    g_ServerModule = LoadLibraryA(dllName);
    if (g_ServerModule == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Connect - failed to LoadLibrary(%s)\n",
              "E:\\FL\\Scratch\\Source\\network\\ServerConnect.cpp", 0x1f, dllName);
        return g_LoadedServer;
    }
    g_LoadedServer = reinterpret_cast<GetServerInterfaceFn>(
        GetProcAddress(g_ServerModule, "GetServerInterface"))();
    g_LoadedChatServer = reinterpret_cast<GetChatServerInterfaceFn>(
        GetProcAddress(g_ServerModule, "GetChatServerInterface"))();
    return g_LoadedServer;
}

// Retail: 0x005b6fb0
IServer* GetLoadedServer()
{
    return g_LoadedServer;
}

// Retail: 0x005b6fc0
IChatServer* GetLoadedChatServer()
{
    return g_LoadedChatServer;
}

// The original takes an argument that it does not read.
// Retail: 0x005b6fd0
void FreeServerModule()
{
    if (g_ServerModule == nullptr)
        return;

    FreeLibrary(g_ServerModule);
    g_ServerModule = nullptr;
    g_LoadedChatServer = nullptr;
    g_LoadedServer = nullptr;
}

// StartServer runs it first; ConnectToServer and LoginToServer run it on failure.
// Retail: 0x005a8260
void ShutdownServerConnection()
{
    if (!IsIntroModeRequested())
    {
        ChatResetForDisconnect(); // returns at once in single player
        if (g_Server != nullptr)
        {
            g_LoginMgr.Logout();
            g_Server->Shutdown();
            FreeServerModule();
            g_Server = nullptr;
            g_ChatServer = nullptr;
        }
        SetPlayerConnectionID(0);
    }
    TeardownConnectLists();
    CleanUpDatabases();
}

// Retail: 0x005a8080
bool StartServer(char const* iniPath)
{
    RefreshLoadingProgress();
    ShutdownServerConnection();
    RefreshLoadingProgress();

    if (SinglePlayer())
    {
        LoadServerModule(g_LocalServerDll);
        SetMultiPlayer(false);
    }
    else
    {
        LoadServerModule("RemoteServer.dll");
        SetMultiPlayer(true);
    }
    RefreshLoadingProgress();

    g_Server = GetLoadedServer();
    g_ChatServer = GetLoadedChatServer();
    if (g_Server == nullptr)
    {
        return false;
    }

    // The original leaves the other fields uninitialised; here they start at zero.
    StartupInfo info;
    memset(&info, 0, sizeof(info));
    // The original passes the exe's own module handle; nullptr names the same module.
    GetModuleFileNameA(nullptr, info.ModulePath, 0x104);
    strcpy(info.INIPath, iniPath);
    info.MaxPlayers = 1;
    info.Port = 0x36d9;
    info.AllowPvp = 1;
    info.AllowNewPlayers = 1;
    return g_Server->Startup(info);
}

IServer* GetLocalServerInterface()
{
    return g_Server;
}

void TickLocalServer(float deltaSeconds)
{
    if (g_Server == nullptr || ShouldSkipLocalServerTick())
    {
        return;
    }
    g_Server->Update();
    g_Server->ElapseTime(deltaSeconds);
}
