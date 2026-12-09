// The three connect paths of the client (start the server and connect, log in, or both, with an
// error dialog on failure) and the player list reset run before a connect and when it is torn
// down.
//
// Retail: freelancer.exe, Client\main.cpp, FUN_004c4a80 and FUN_004c4bc0 (the list reset).

#include "ConnectFlow.h"

#include "NeuroNet/Chat/ChatInit.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Common/CmnMisc.h"
#include "NeuroNet/Missions/BestPath.h"              // g_BestPaths -- DAT_0067294c
#include "Core/Player.h" // the player-state lists (DAT_00672960 / DAT_0067296c / ...)
#include "NeuroNet/Missions/NNStoryStar.h"
#include "LoginMgr.h"
#include "NeuroNet/Dialogs/NNError.h"
#include "Space/PlayerSpawn.h"   // GetPlayerConnectionID (DAT_00673344)
#include "ServerConnect.h"
#include "Resources/StringIDs.h"

#include <list>

// Retail: 0x005a8770
bool ConnectToServer(char const* iniPath)
{
    RefreshLoadingProgress();
    PreConnectReset();

    if (StartServer(iniPath))
    {
        int const result = g_LoginMgr.Connect(true);
        if (result == SERVER_WAIT_ANSWERED)
        {
            return true;
        }
        // A generic failure is not reported when the server already dropped us (DAT_0067ecbe).
        if (result == SERVER_WAIT_SESSION_FULL)
        {
            CNNError::RunModal(IDS_ERR_SERVER_FULL, true, nullptr);
        }
        else if (result == SERVER_WAIT_WRONG_PASSWORD)
        {
            CNNError::RunModal(IDS_ERR_WRONG_PASSWORD, true, nullptr);
        }
        else if (!g_ServerDisconnected)
        {
            CNNError::RunModal(IDS_ERR_CONNECT_FAILED, true, nullptr);
        }
    }

    ShutdownServerConnection(); // inlined in retail
    return false;
}

// Retail: 0x005a8840
bool LoginToServer()
{
    if (g_Server == nullptr)
    {
        return false;
    }

    int result;
    if (SinglePlayer())
    {
        g_LoginMgr.SetCreateAccount(0);
        result = g_LoginMgr.Login();
        if (result != SERVER_WAIT_ANSWERED && g_LoginMgr.GetLoginStatus() == LOGIN_NO_ACCOUNT)
        {
            g_LoginMgr.SetCreateAccount(1);
            result = g_LoginMgr.Login();
        }
    }
    else
    {
        result = g_LoginMgr.Login();
    }

    if (result == SERVER_WAIT_ANSWERED)
    {
        ChatResetForConnect(); // FUN_0046b2b0 (returns at once in single player)
        return true;
    }

    if (result != SERVER_WAIT_CANCELLED)
    {
        // Keyed on the login status byte (DAT_0067e969); a generic failure is not reported when
        // the server already dropped us (DAT_0067ecbe).
        if (g_LoginMgr.GetLoginStatus() == LOGIN_BANNED)
        {
            CNNError::RunModal(IDS_ERR_ACCOUNT_BANNED, true, nullptr);
        }
        else if (g_LoginMgr.GetLoginStatus() == LOGIN_ALREADY_LOGGED_IN)
        {
            CNNError::RunModal(IDS_ERR_ACCOUNT_IN_USE, true, nullptr);
        }
        else if (g_LoginMgr.GetLoginStatus() == LOGIN_ACCOUNT_LOCKED)
        {
            CNNError::RunModal(IDS_ERR_ACCOUNT_LOCKED_BY_ADMIN, true, nullptr);
        }
        else if (!g_ServerDisconnected)
        {
            CNNError::RunModal(IDS_ERR_ACCOUNT_NOT_VALID, true, nullptr);
        }
    }

    ShutdownServerConnection(); // inlined in retail
    return false;
}

// Retail: 0x005a8960
bool ConnectAndLogin(char const* iniPath)
{
    if (!ConnectToServer(iniPath))
    {
        return false;
    }
    return LoginToServer();
}

// Helpers local to this file.
namespace
{
    // The steps FUN_004c4a80 and FUN_004c4bc0 share, in retail order.
    void ClearPlayerConnectLists()
    {
        GetPlayerCollisionGroupList().clear();
        // DAT_00672960; neither revision counter is touched.
        GetPlayerEquipDescList().Clear();
        g_BestPaths.clear();
        ClearPlayerVisitMap();
        StoryStarReset();
        StoryStarSetRankUp(0);
    }
} // namespace

// Retail: 0x004c4a80
void PreConnectReset()
{
    ClearPlayerShipArchAndHealth();
    ResetPlayerWaypoints();
    ClearPlayerConnectLists();
}

void TeardownConnectLists()
{
    // FUN_004c4bc0: FUN_004c4a80 without the two stores and the waypoint reset.
    ClearPlayerConnectLists();
}
