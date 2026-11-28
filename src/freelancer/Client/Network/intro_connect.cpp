// Computes the state the client starts in: the main menu, or, when freelancer.ini [Login] names
// a login and a character, the base or space after an automatic connect and login.
//
// Retail: freelancer.exe, Client\main.cpp ComputeInitialEnvironment (FUN_005b20a0).

#include "Network/intro_connect.h"

#include "Core/player_state.h" // GetPlayerBaseIdRetail (FUN_004c4810's DAT_00673358)
#include "Network/connect_flow.h"
#include "Core/globals.h"
#include "Core/client_state.h"
#include "Network/login_mgr.h"

#include "common_misc.h" // SinglePlayer
#include "dacom.h" // FDUMP

#include <string.h>
#include <windows.h>

// The multiplayer session test: whether a server record has a valid address and session.
// FUN_005accb0 (cdecl): true when the server record's +0x28 and +0x98 are both non-zero. Sole
// caller: FUN_005b20a0 with &DAT_0067e84c, the login manager's current server.
static bool MenuMpSessionIsReady(FServerInfo const* Server)
{
    // FUN_005accb0. No null test on the argument.
    if (Server->bAddressValid == 0)
        return false;
    if (Server->bSessionValid == 0)
        return false;
    return true;
}

int ComputeInitialEnvironment()
{
    // FUN_005b20a0. Default result 6 (menu, IntroFocus).
    int Result = kClientStateMenu;
    // The [Login] auto-login: CLoginMgr::LoadConfig (FUN_005a82d0) fills both names from
    // [Login]; the character name is DAT_0067e9a0.
    bool const bAutoLogin =
        !G_LoginMgr.LoginName.empty() && G_LoginMgr.SelectCharacterName[0] != 0;
    if (bAutoLogin)
    {
        // FUN_005accb0 on DAT_0067e84c.
        if (SinglePlayer() || MenuMpSessionIsReady(&G_LoginMgr.CurrentServer))
        {
            Result = kClientStateQuit;
            if (ConnectAndLogin(g_display.ini_path.Text) &&        // FUN_005a8960
                G_LoginMgr.RequestCharacterInfo() != 0 &&          // FUN_005aa680
                G_LoginMgr.SelectAutoCharacter())                  // FUN_005ab0f0
            {
                // FUN_004c4810: the player's base (DAT_00673358) is set.
                Result = (GetPlayerBaseIdRetail() & 0x3fffffffu) != 0 ? kClientStateBase
                                                                      : kClientStateSpace;
            }
            if (Result == kClientStateQuit)
            {
                FDUMP(kFdumpError, "%s(%d) : *** ERROR: %s", "E:\\FL\\Scratch\\Source\\Client\\main.cpp",
                      0x476, "ComputeInitialEnvironment() failed - exiting Freelancer");
            }
        }
    }
    return Result;
}
