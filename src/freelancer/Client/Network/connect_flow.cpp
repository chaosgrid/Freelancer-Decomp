// The three connect paths of the client (start the server and connect, log in, or both, with an
// error dialog on failure) and the player list reset run before a connect and when it is torn
// down.
//
// Retail: freelancer.exe, Client\main.cpp, FUN_004c4a80 and FUN_004c4bc0 (the list reset).

#include "Network/connect_flow.h"

#include "NeuroNet/Chat/chat_init.h"      // ChatResetForConnect (FUN_0046b2b0)
#include "Common/INIReader.h"     // RefreshLoadingProgress
#include "Server/Pub.h"  // IServer
#include "Common/CmnMisc.h"    // SinglePlayer
#include "NeuroNet/Missions/best_path.h"              // g_BestPaths -- DAT_0067294c
#include "Core/player_state.h" // the player-state lists (DAT_00672960 / DAT_0067296c / ...)
#include "Common/Goods.h"           // EquipDescList
#include "NeuroNet/Missions/nn_story_star.h"          // StoryStarReset (FUN_004b9bb0), StoryStarSetRankUp (FUN_004b9b20)
#include "Network/login_mgr.h"
#include "NeuroNet/Dialogs/nn_error.h"       // NNErrorRunModal (FUN_00473cb0)
#include "Space/player_spawn.h"   // GetPlayerConnectionID (DAT_00673344)
#include "Network/server_connect.h"
#include "Resources/StringIDs.h"

#include <list>

// FUN_005a8770 (cdecl).
bool ConnectToServer(char const* iniPath)
{
    RefreshLoadingProgress();
    PreConnectReset();                      // FUN_004c4a80

    if (StartServer(iniPath))
    {
        int const result = g_LoginMgr.Connect(true);
        if (result == 1)
        {
            return true;
        }
        // A generic failure is not reported when the server already dropped us (DAT_0067ecbe).
        if (result == 4)
        {
            NNErrorRunModal(IDS_ERR_SERVER_FULL, true, nullptr);
        }
        else if (result == 6)
        {
            NNErrorRunModal(IDS_ERR_WRONG_PASSWORD, true, nullptr);
        }
        else if (!g_ServerDisconnected)
        {
            NNErrorRunModal(IDS_ERR_CONNECT_FAILED, true, nullptr);
        }
    }

    ShutdownServerConnection(); // inlined in retail
    return false;
}

// FUN_005a8840 (cdecl).
bool LoginToServer()
{
    if (g_Server == nullptr)
    {
        return false;
    }

    int result;
    if (SinglePlayer())
    {
        g_LoginMgr.m_CreateAccount = 0;      // DAT_0067e960
        result = g_LoginMgr.Login();
        if (result != 1 && g_LoginMgr.m_LoginStatus == 2)
        {
            g_LoginMgr.m_CreateAccount = 1;
            result = g_LoginMgr.Login();
        }
    }
    else
    {
        result = g_LoginMgr.Login();
    }

    if (result == 1)
    {
        ChatResetForConnect(); // FUN_0046b2b0 (returns at once in single player)
        return true;
    }

    if (result != 2)
    {
        // Keyed on the login status byte (DAT_0067e969); a generic failure is not reported when
        // the server already dropped us (DAT_0067ecbe).
        if (g_LoginMgr.m_LoginStatus == LOGIN_BANNED)
        {
            NNErrorRunModal(IDS_ERR_ACCOUNT_BANNED, true, nullptr);
        }
        else if (g_LoginMgr.m_LoginStatus == LOGIN_ALREADY_LOGGED_IN)
        {
            NNErrorRunModal(IDS_ERR_ACCOUNT_IN_USE, true, nullptr);
        }
        else if (g_LoginMgr.m_LoginStatus == LOGIN_ACCOUNT_LOCKED)
        {
            NNErrorRunModal(IDS_ERR_ACCOUNT_LOCKED_BY_ADMIN, true, nullptr);
        }
        else if (!g_ServerDisconnected)
        {
            NNErrorRunModal(IDS_ERR_ACCOUNT_NOT_VALID, true, nullptr);
        }
    }

    ShutdownServerConnection(); // inlined in retail
    return false;
}

// FUN_005a8960 (cdecl).
bool ConnectAndLogin(char const* iniPath)
{
    if (!ConnectToServer(iniPath))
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
        GetPlayerEquipDescListRetail().m_Items.clear();
        g_BestPaths.clear();                         // DAT_0067294c (FUN_004c5a80)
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
