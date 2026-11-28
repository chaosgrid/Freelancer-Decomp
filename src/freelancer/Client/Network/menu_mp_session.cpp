// The multiplayer session test: whether a server record has a valid address and session.
//
// Retail: freelancer.exe, FUN_005accb0.

#include "Network/menu_mp_session.h"

#include "Network/login_mgr.h"   // FServerInfo

bool MenuMpSessionIsReady(FServerInfo const* Server)
{
    // FUN_005accb0. No null test on the argument.
    if (Server->bAddressValid == 0)
        return false;
    if (Server->bSessionValid == 0)
        return false;
    return true;
}
