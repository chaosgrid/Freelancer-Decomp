// The per-frame tick: runs the timers, the server disconnect check, the Win3D roots, the local
// server and the client state machine; and the material-animation tick the frames of the states
// run.
//
// The entry points are declared in FrameTick.h; the render frame bracket the states use is the
// render manager's (Core/RenderMgr.cpp).
//
// Retail: freelancer.exe, Client\main.cpp (the frame function).

#include "FrameTick.h"

#include "Space/Effects/ClientEquipFX.h"
#include "ClientState.h"
#include "Space/CockpitLoad.h"
#include "GameFlow/GF.h"
#include "Common/Audio/ClientSoundArch.h"
#include "GameFlow/LocationController.h"
#include "Common/Audio/SoundConfig.h"
#include "GameOptions.h"
#include "Globals.h"
#include "RenderMgr.h"
#include "FrameTimer.h"
#include "Space/HUD/HUD.h"
#include "Network/LoginMgr.h"             // g_Server (DAT_0067ecd0), DAT_0067ecbe / DAT_0067ecbf
#include "MainCommandHandler.h"  // DAT_0067ecbd (FUN_005b2c50 / FUN_005b2c60)
#include "Interface/Pages/MenuNavState.h"      // FUN_00564b10 / FUN_00564b20, FUN_00575430
#include "NeuroNet/Dialogs/NNError.h"              // FUN_00473cb0
#include "Space/PlayerBehavior.h"
#include "Network/ServerConnect.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"
#include "Common/Graphics/EngineLight.h"
#include "Space/Environment/StarSys.h"
#include "Space/Effects/TradeLaneRingRuntime.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/Win3DRenderables.h"

#include "DALib/DALib.h"
#include "Alchemy/Alchemy.h"
#include "Common/AnimDB.h"
#include "Common/PhySys.h"
#include "Common/CmnMisc.h"   // SinglePlayer
#include "Common/Timing.h" // Timing::UpdateGlobalTime
#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "Resources/StringIDs.h"

#include <float.h>
#include <stdio.h>
#include <windows.h>

// Variables local to this file.
namespace
{
    // DAT_0067ecb0 -- the IServer* the frame saw last. Only FUN_005b2890 touches it.
    IServer* g_FrameLastServer = nullptr;
} // namespace

// FUN_005b2890, cdecl(double dt) -- WinMain passes FUN_0042d680 read before the message pump.
// Every state (space LAB_0054b000, GF FUN_00558c10, IntroFocus FUN_00573eb0, MissionBriefing
// LAB_0043d360) begins, draws and presents its own frame inside its slot 14; the frame function
// only runs the timers, the disconnect check, the Win3D roots, the local server and the state
// machine.
void TickClientFrame(double deltaSeconds)
{
    // FUN_0042d740.
    if (!ShouldSkipLocalServerTick())
        Timing::UpdateGlobalTime(deltaSeconds);

    // The server pointer changed since the last frame (DAT_0067ecb0 against DAT_0067ecd0).
    bool serverChanged = false;
    if (g_FrameLastServer != g_Server)
    {
        serverChanged = true;
        g_FrameLastServer = g_Server;
    }

    // No quit pending (DAT_0067ecbd), multiplayer, and the server dropped us (DAT_0067ecbe): the
    // "connection lost" box FUN_00473cb0(0x737, 0, 0) when the connect response had arrived
    // (DAT_0067ecbf); FUN_005a8260; unless the server select page is up (FUN_00564b20), the
    // intro mode request 3 (FUN_00564b10) and the quit flag.
    if (!ClientQuitRequested() && !SinglePlayer() && g_ServerDisconnected)
    {
        if (g_ServerConnected)
            CNNError::RunModal(IDS_ERR_CONNECTION_LOST, false, nullptr);
        g_ServerDisconnected = false;
        g_ServerConnected = false;
        ShutdownServerConnection();
        if (!MenuNavIsServerSelectActive())
        {
            MenuNavSetIntroModeRequest(INTRO_MODE_SERVER_SELECT);
            SetClientQuitRequested(true);
        }
    }

    // FUN_0059e080(dt) -- the only per-frame Update of the registered Win3D roots (modal
    // dialogs included); the NN modal loops call it themselves.
    Win3DUpdateAll(deltaSeconds);

    // IServer slot 11 Update and slot 12 ElapseTime, both inside TickLocalServer.
    TickLocalServer((float)deltaSeconds);

    // NextState 0 = stay; CurrentState is DAT_0067ecac as last read.
    int nextState = CLIENT_STATE_STAY;
    IEnvironment* currentState = g_Client.CurrentState;
    bool forceIntro = false;

    // The server went away this frame while the current state is not the IntroFocus
    // (FUN_00575430): in multiplayer the menu is asked for server select, then back to the
    // intro.
    if (serverChanged && g_Server == nullptr && currentState != GetIntroFocusState())
    {
        if (!SinglePlayer())
            MenuNavSetIntroModeRequest(INTRO_MODE_SERVER_SELECT);
        forceIntro = true;
    }
    else
    {
        // A live state runs its slot 14 unless a quit is pending; DAT_0067ecac is read again
        // after it.
        if (currentState != nullptr)
        {
            if (ClientQuitRequested())
            {
                forceIntro = true;
            }
            else
            {
                nextState = currentState->Update((float)deltaSeconds);
                currentState = g_Client.CurrentState;
            }
        }
        // A quit pending now (set before or by the slot 14) forces the intro.
        if (!forceIntro && ClientQuitRequested())
            forceIntro = true;
    }

    // State 6 is IntroFocus.
    if (forceIntro)
    {
        nextState = CLIENT_STATE_MENU;
        SetClientQuitRequested(false);
    }

    // A state queued by FUN_005b2c70 (DAT_0067ecc4) wins and is cleared.
    nextState = ConsumePendingClientState(nextState);

    // FUN_005b2a30.
    if (nextState != CLIENT_STATE_STAY)
    {
        currentState = EnterClientState(nextState, currentState);
        g_Client.CurrentState = currentState;
    }

    if (currentState == nullptr)
        PostQuitMessage(0);
}

void TickMaterialAnimationPlayback(float deltaSeconds)
{
    // FUN_0041b2e0. No null tests: both DALib globals are live from engine init on.
    DALib::g_TextureLib->TickAllPlayback(0, deltaSeconds);   // slot 0x20 (0, dt)
    DALib::g_MatAnimLibrary->TickAnimationInstances(-1, deltaSeconds);         // slot 0x18 (-1, dt)
}
