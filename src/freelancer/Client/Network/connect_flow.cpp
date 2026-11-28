// The three connect paths of the client (start the server and connect, log in, or both, with an
// error dialog on failure) and the player list reset run before a connect and when it is torn
// down.
//
// Retail: freelancer.exe, Client\main.cpp, FUN_004c4a80 and FUN_004c4bc0 (the list reset).

#include "Network/connect_flow.h"

#include "NeuroNet/Chat/chat_init.h"      // ChatResetForConnect (FUN_0046b2b0)
#include "common_ini.h"     // RefreshLoadingProgress
#include "server_pub.h"  // IServer
#include "common_misc.h"    // SinglePlayer
#include "NeuroNet/Missions/best_path.h"              // G_BestPaths -- DAT_0067294c
#include "Core/player_state.h" // the player-state lists (DAT_00672960 / DAT_0067296c / ...)
#include "common_goods.h"           // EquipDescList
#include "NeuroNet/Missions/nn_story_star.h"          // StoryStarReset (FUN_004b9bb0), StoryStarSetRankUp (FUN_004b9b20)
#include "Network/login_mgr.h"
#include "NeuroNet/Dialogs/nn_error.h"       // NnErrorRunModal (FUN_00473cb0)
#include "Space/player_spawn.h"   // GetPlayerConnectionId (DAT_00673344)
#include "Network/server_connect.h"
#include "string_ids.h"

#include <list>

// FUN_005a8770 (cdecl).
bool ConnectToServer(char const* IniPath)
{
    RefreshLoadingProgress();
    PreConnectReset();                      // FUN_004c4a80

    if (StartServer(IniPath))
    {
        int const Result = G_LoginMgr.Connect(true);
        if (Result == 1)
        {
            return true;
        }
        // A generic failure is not reported when the server already dropped us (DAT_0067ecbe).
        if (Result == 4)
        {
            NnErrorRunModal(IDS_ERR_SERVER_FULL, true, nullptr);
        }
        else if (Result == 6)
        {
            NnErrorRunModal(IDS_ERR_WRONG_PASSWORD, true, nullptr);
        }
        else if (!G_bServerDisconnected)
        {
            NnErrorRunModal(IDS_ERR_CONNECT_FAILED, true, nullptr);
        }
    }

    ShutdownServerConnection(); // inlined in retail
    return false;
}

// FUN_005a8840 (cdecl).
bool LoginToServer()
{
    if (G_Server == nullptr)
    {
        return false;
    }

    int Result;
    if (SinglePlayer())
    {
        G_LoginMgr.bCreateAccount = 0;      // DAT_0067e960
        Result = G_LoginMgr.Login();
        if (Result != 1 && G_LoginMgr.LoginStatus == 2)
        {
            G_LoginMgr.bCreateAccount = 1;
            Result = G_LoginMgr.Login();
        }
    }
    else
    {
        Result = G_LoginMgr.Login();
    }

    if (Result == 1)
    {
        ChatResetForConnect(); // FUN_0046b2b0 (returns at once in single player)
        return true;
    }

    if (Result != 2)
    {
        // Keyed on the login status byte (DAT_0067e969); a generic failure is not reported when
        // the server already dropped us (DAT_0067ecbe).
        if (G_LoginMgr.LoginStatus == kLoginBanned)
        {
            NnErrorRunModal(IDS_ERR_ACCOUNT_BANNED, true, nullptr);
        }
        else if (G_LoginMgr.LoginStatus == kLoginAlreadyLoggedIn)
        {
            NnErrorRunModal(IDS_ERR_ACCOUNT_IN_USE, true, nullptr);
        }
        else if (G_LoginMgr.LoginStatus == kLoginAccountLocked)
        {
            NnErrorRunModal(IDS_ERR_ACCOUNT_LOCKED_BY_ADMIN, true, nullptr);
        }
        else if (!G_bServerDisconnected)
        {
            NnErrorRunModal(IDS_ERR_ACCOUNT_NOT_VALID, true, nullptr);
        }
    }

    ShutdownServerConnection(); // inlined in retail
    return false;
}

// FUN_005a8960 (cdecl).
bool ConnectAndLogin(char const* IniPath)
{
    if (!ConnectToServer(IniPath))
    {
        return false;
    }
    return LoginToServer();
}

namespace
{
    // The steps FUN_004c4a80 and FUN_004c4bc0 share, in retail order.
    void ClearPlayerConnectLists()
    {
        GetPlayerCollisionGroupListRetail().clear(); // DAT_0067296c
        // DAT_00672960; neither revision counter is touched.
        GetPlayerEquipDescListRetail().Items.clear();
        G_BestPaths.clear();                         // DAT_0067294c (FUN_004c5a80)
        ClearPlayerVisitMapRetail();                 // DAT_00673320
        StoryStarReset();
        StoryStarSetRankUp(0);
    }
}

void PreConnectReset()
{
    // FUN_004c4a80.
    ClearPlayerShipArchAndHealthRetail(); // DAT_0067337c, DAT_00673380
    ResetPlayerWaypointsRetail();         // FUN_004c46c0 inlined
    ClearPlayerConnectLists();
}

void TeardownConnectLists()
{
    // FUN_004c4bc0: FUN_004c4a80 without the two stores and the waypoint reset.
    ClearPlayerConnectLists();
}
