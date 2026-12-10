// Computes the state the client starts in: the main menu, or, when freelancer.ini [Login] names
// a login and a character, the base or space after an automatic connect and login.
//
// Retail: freelancer.exe, Client\main.cpp.

#include "IntroConnect.h"

#include "Core/Player.h"
#include "ConnectFlow.h"
#include "Core/Globals.h"
#include "Core/ClientState.h"
#include "LoginMgr.h"

#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Common/FLIDMaker.h"

#include <string.h>
#include <windows.h>

// Helpers local to this file.
namespace
{
    // The multiplayer session test: whether a server record has a valid address and session.
    // Sole caller: ComputeInitialEnvironment with the login manager's current server.
    // Retail: 0x005accb0
    bool MenuMPSessionIsReady(ServerInfo const* server)
    {
        // No null test on the argument, as in the original.
        if (server->AddressValid == 0)
            return false;
        if (server->SessionValid == 0)
            return false;
        return true;
    }
} // namespace

// Retail: 0x005b20a0
int ComputeInitialEnvironment()
{
    // The default result is the menu (CIntroFocus).
    int result = CLIENT_STATE_MENU;
    // The [Login] auto-login: CLoginMgr::LoadConfig fills both names from [Login].
    bool const autoLogin =
        !g_LoginMgr.GetLoginNameRef().empty() && g_LoginMgr.GetSelectCharacterName()[0] != 0;
    if (!autoLogin)
        return result;

    if (SinglePlayer() || MenuMPSessionIsReady(&g_LoginMgr.GetCurrentServerRef()))
    {
        result = CLIENT_STATE_QUIT;
        if (ConnectAndLogin(g_Display.INIPath.Text) &&
            g_LoginMgr.RequestCharacterInfo() != 0 &&
            g_LoginMgr.SelectAutoCharacter())
        {
            // With a player base the client starts docked there, otherwise in space.
            result = (GetPlayerBaseID() & FLIDMaker::ID_VALUE_MASK) != 0 ? CLIENT_STATE_BASE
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
