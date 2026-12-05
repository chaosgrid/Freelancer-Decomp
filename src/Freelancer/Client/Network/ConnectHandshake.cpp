// The connect handshake: the exported HandleConnectError that remoteserver.dll calls with the
// DirectPlay connect result, and WaitForServerResponse, which polls for the server's answer.
//
// Retail: freelancer.exe, HandleConnectError (export ordinal 69) and WaitForServerResponse.

#include "ConnectHandshake.h"

#include "Core/RenderMgr.h"    // BeginClientRenderFrame / EndClientRenderFrame
#include "Server/Pub.h"
#include "Server/IServer.h"    // IServer
#include "SDK/DPlay8Min.h"           // DPNERR_INVALIDPASSWORD, DPNERR_SESSIONFULL
#include "Common/CmnMisc.h"          // SinglePlayer
#include "Common/Timing.h"        // Timing::read
#include "Core/FrameTimer.h"           // PumpMessages, GetClientFrameTimeCapped
#include "Interface/EventHandler.h" // HUDPostCommand (FUN_005763b0)
#include "LoginMgr.h"
#include "Interface/Pages/MenuNavState.h"     // FUN_00564b10 / FUN_00564b20
#include "ServerConnect.h"       // ShutdownServerConnection (FUN_005a8260)
#include "NeuroNet/Dialogs/BlockingDialog.h"   // FUN_00474520 / FUN_00474590
#include "NeuroNet/Dialogs/NNNetworkOperation.h" // FUN_00473ad0 / FUN_00473b60 / FUN_00473be0
#include "Interface/Win3D.h"                // Win3DUpdateAll / Win3DDrawAll
#include "Resources/StringIDs.h"

// Retail .data:0067ea50 -- the DirectPlay connect HRESULT HandleConnectError records; zeroed
// and polled by WaitForServerResponse.
long g_ConnectResult = 0;

// Retail .data:0067ea54 -- 1 while WaitForServerResponse runs. Nothing in freelancer.exe
// reads it.
bool g_WaitingForServer = false;

// Retail .text:005a8760 HandleConnectError.
extern "C" __declspec(dllexport) void __cdecl HandleConnectError(long result)
{
    g_ConnectResult = result;
}

// Retail .text:005a89b0 (cdecl).
ServerWaitResult WaitForServerResponse(unsigned char* response, float mpTimeout, float spTimeout)
{
    g_WaitingForServer = true;
    ServerWaitResult result = SERVER_WAIT_ANSWERED;
    g_ConnectResult = 0;
    float const startTime = (float)Timing::Read(); // FSTP float

    if (!SinglePlayer())
    {
        BlockingDialogOpen(); // FUN_00474520
    }

    // x87: the loop ends only when Timeout < Elapsed; equal or unordered keeps pumping.
    while (*response == 0 && !g_ServerDisconnected && g_ConnectResult == 0 && g_Server != nullptr)
    {
        g_Server->Update(); // +0x2c
        double const elapsed = Timing::Read() - (double)startTime;
        double const timeout = (double)(SinglePlayer() ? spTimeout : mpTimeout);
        if (timeout < elapsed)
        {
            break;
        }
    }

    if (!SinglePlayer())
    {
        BlockingDialogClose(); // FUN_00474590
    }

    if (!SinglePlayer() && *response == 0)
    {
        if (g_ServerDisconnected)
        {
            result = SERVER_WAIT_FAILED;
        }
        else if (g_ConnectResult == 0)
        {
            // The NN_NetworkOperation wait.
            NNNetworkOperationOpen(IDS_MP_PLEASE_WAIT); // FUN_00473ad0
            int exitCode = 0;              // FUN_005b0b60's out slot
            while (*response == 0)
            {
                // A drop or a DirectPlay error ends the wait as it is.
                if (g_ServerDisconnected || g_ConnectResult != 0)
                {
                    break;
                }
                // The dialog was dismissed, or WM_QUIT.
                if (!NNNetworkOperationIsOpen() || !PumpMessages(&exitCode))
                {
                    result = SERVER_WAIT_CANCELLED;
                    break;
                }
                if (g_Server == nullptr)
                {
                    result = SERVER_WAIT_FAILED;
                    break;
                }
                g_Server->Update(); // +0x2c
                // x87, against the float start: equal or unordered goes on.
                double const elapsed = Timing::Read() - (double)startTime;
                if ((double)spTimeout < elapsed)
                {
                    result = SERVER_WAIT_FAILED;
                    break;
                }
                Win3DUpdateAll(GetClientFrameTimeCapped()); // FUN_0059e080(FUN_0042d680())
                if (BeginClientRenderFrame())               // FUN_00424f30
                {
                    Win3DDrawAll();         // FUN_0059e300
                    EndClientRenderFrame(); // FUN_00425080 + FUN_00425140
                }
            }
            NNNetworkOperationClose(); // FUN_00473b60
            if (g_ServerDisconnected)
            {
                result = SERVER_WAIT_FAILED;
            }
        }
    }
    else if (g_ServerDisconnected)
    {
        result = SERVER_WAIT_FAILED;
    }

    if (g_ConnectResult != 0)
    {
        // DPNERR HRESULTs.
        if (g_ConnectResult == DPNERR_INVALIDPASSWORD)
        {
            result = SERVER_WAIT_WRONG_PASSWORD;
        }
        else
        {
            result = (g_ConnectResult != DPNERR_SESSIONFULL) ? SERVER_WAIT_CONNECT_ERROR : SERVER_WAIT_SESSION_FULL;
        }
        g_WaitingForServer = false;
        return result;
    }

    if (result == SERVER_WAIT_CANCELLED && !SinglePlayer())
    {
        // The player dismissed the NN_NetworkOperation wait. Unless the server-select page is
        // up (DAT_0067c204), drop the connection and send the menu back to server select.
        if (!MenuNavIsServerSelectActive())
        {
            ShutdownServerConnection();    // FUN_005a8260
            MenuNavSetIntroModeRequest(INTRO_MODE_SERVER_SELECT); // FUN_00564b10(3)
            HUDPostCommand(USER_EXIT_GAME, 0);       // FUN_005763b0(0xc5, 0)
        }
    }

    g_WaitingForServer = false;
    return result;
}
