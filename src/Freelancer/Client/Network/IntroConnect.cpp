// Computes the state the client starts in: the main menu, or, when freelancer.ini [Login] names
// a login and a character, the base or space after an automatic connect and login.
//
// Retail: freelancer.exe, Client\main.cpp ComputeInitialEnvironment (FUN_005b20a0).

#include "IntroConnect.h"

#include "Core/Player.h" // GetPlayerBaseIDRetail (FUN_004c4810's DAT_00673358)
#include "ConnectFlow.h"
#include "Core/Globals.h"
#include "Core/ClientState.h"
#include "LoginMgr.h"

#include "Common/CmnMisc.h" // SinglePlayer
#include "DACOM/DACOM.h" // FDUMP

#include <string.h>
#include <windows.h>

// Helpers local to this file.
namespace
{
    // The multiplayer session test: whether a server record has a valid address and session.
    // FUN_005accb0 (cdecl): true when the server record's +0x28 and +0x98 are both non-zero. Sole
    // caller: FUN_005b20a0 with &DAT_0067e84c, the login manager's current server.
    bool MenuMPSessionIsReady(ServerInfo const* server)
    {
        // FUN_005accb0. No null test on the argument.
        if (server->addressValid == 0)
            return false;
        if (server->sessionValid == 0)
            return false;
        return true;
    }
} // namespace

int ComputeInitialEnvironment()
{
    // FUN_005b20a0. Default result 6 (menu, IntroFocus).
    int result = CLIENT_STATE_MENU;
    // The [Login] auto-login: CLoginMgr::LoadConfig (FUN_005a82d0) fills both names from
    // [Login]; the character name is DAT_0067e9a0.
    bool const autoLogin =
        !g_LoginMgr.GetLoginNameRef().empty() && g_LoginMgr.GetSelectCharacterName()[0] != 0;
    if (!autoLogin)
        return result;

    // FUN_005accb0 on DAT_0067e84c.
    if (SinglePlayer() || MenuMPSessionIsReady(&g_LoginMgr.GetCurrentServerRef()))
    {
        result = CLIENT_STATE_QUIT;
        if (ConnectAndLogin(g_Display.m_INIPath.m_Text) &&        // FUN_005a8960
            g_LoginMgr.RequestCharacterInfo() != 0 &&          // FUN_005aa680
            g_LoginMgr.SelectAutoCharacter())                  // FUN_005ab0f0
        {
            // FUN_004c4810: the player's base (DAT_00673358) is set.
            result = (GetPlayerBaseIDRetail() & 0x3fffffff) != 0 ? CLIENT_STATE_BASE
                                                                  : CLIENT_STATE_SPACE;
        }
        if (result == CLIENT_STATE_QUIT)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", "E:\\FL\\Scratch\\Source\\Client\\main.cpp",
                  0x476, "ComputeInitialEnvironment() failed - exiting Freelancer");
        }
    }
    return result;
}
