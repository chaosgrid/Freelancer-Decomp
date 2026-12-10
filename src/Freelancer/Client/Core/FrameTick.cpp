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
#include "Network/LoginMgr.h"
#include "MainCommandHandler.h"
#include "Interface/Pages/MenuNavState.h"
#include "NeuroNet/Dialogs/NNError.h"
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
#include "Common/CmnMisc.h"
#include "Common/Timing.h"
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
    // The IServer* the frame saw last. Only TickClientFrame touches it.
    IServer* g_FrameLastServer = nullptr;
} // namespace

// WinMain passes GetClientFrameTimeCapped read before the message pump. Every state (CSpaceApp,
// CGF, CIntroFocus, CMissionBriefing) begins, draws and presents its own frame inside its Update;
// the frame function only runs the timers, the disconnect check, the Win3D roots, the local
// server and the state machine.
// Retail: 0x005b2890
void TickClientFrame(double deltaSeconds)
{
    if (!ShouldSkipLocalServerTick())
        Timing::UpdateGlobalTime(deltaSeconds);

    // The server pointer changed since the last frame.
    bool serverChanged = false;
    if (g_FrameLastServer != g_Server)
    {
        serverChanged = true;
        g_FrameLastServer = g_Server;
    }

    // No quit pending, multiplayer, and the server dropped us: the "connection lost" box when
    // the connect response had arrived; the connection shut down; unless the server select page
    // is up, the intro mode request INTRO_MODE_SERVER_SELECT and the quit flag.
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

    // The only per-frame Update of the registered Win3D roots (modal dialogs included); the NN
    // modal loops call it themselves.
    Win3DUpdateAll(deltaSeconds);

    // IServer Update and ElapseTime, both inside TickLocalServer.
    TickLocalServer((float)deltaSeconds);

    // CLIENT_STATE_STAY = stay; currentState is g_ClientGlobals.CurrentState as last read.
    int nextState = CLIENT_STATE_STAY;
    IEnvironment* currentState = g_ClientGlobals.CurrentState;
    bool forceIntro = false;

    // The server went away this frame while the current state is not CIntroFocus: in
    // multiplayer the menu is asked for server select, then back to the intro.
    if (serverChanged && g_Server == nullptr && currentState != GetIntroFocusState())
    {
        if (!SinglePlayer())
            MenuNavSetIntroModeRequest(INTRO_MODE_SERVER_SELECT);
        forceIntro = true;
    }
    else
    {
        // A live state runs its Update unless a quit is pending; g_ClientGlobals.CurrentState is read
        // again after it.
        if (currentState != nullptr)
        {
            if (ClientQuitRequested())
            {
                forceIntro = true;
            }
            else
            {
                nextState = currentState->Update((float)deltaSeconds);
                currentState = g_ClientGlobals.CurrentState;
            }
        }
        // A quit pending now (set before or by the Update) forces the intro.
        if (!forceIntro && ClientQuitRequested())
            forceIntro = true;
    }

    // CLIENT_STATE_MENU is CIntroFocus.
    if (forceIntro)
    {
        nextState = CLIENT_STATE_MENU;
        SetClientQuitRequested(false);
    }

    // A state queued by QueueLoadGameCharacter wins and is cleared.
    nextState = ConsumePendingClientState(nextState);

    if (nextState != CLIENT_STATE_STAY)
    {
        currentState = EnterClientState(nextState, currentState);
        g_ClientGlobals.CurrentState = currentState;
    }

    if (currentState == nullptr)
        PostQuitMessage(0);
}

// Retail: 0x0041b2e0
void TickMaterialAnimationPlayback(float deltaSeconds)
{
    // No null tests: both DALib globals are live from engine init on.
    DALib::g_TextureLib->TickAllPlayback(0, deltaSeconds);
    DALib::g_MatAnimLibrary->TickAnimationInstances(-1, deltaSeconds);
}
