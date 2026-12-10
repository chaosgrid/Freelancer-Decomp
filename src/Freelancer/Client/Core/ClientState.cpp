// The client state machine: entering a state (quit, space, base, menu, load game, mission
// briefing) and the queued load-game request.
//
// The state ids and the entry points are declared in ClientState.h; the CIntroFocus state object
// (the main menu) is in Interface/Pages/MenuNavState.cpp.
//
// Retail: freelancer.exe, Client\main.cpp.

#include "ClientState.h"

#include "Common/INIReader.h"
#include "Interface/LoadingScreen.h"
#include "DataConfigProgress.h"
#include "Globals.h"
#include "Common/Mouse.h"
#include "Network/LoginMgr.h"
#include "Interface/Pages/MenuNavState.h"
#include "Interface/Pages/PageAccountSelect.h"
#include "Interface/Pages/PageCharacterCreate.h"
#include "Interface/Pages/PageCharacterSelect.h"
#include "Interface/Pages/PageCharacterSelectSingle.h"
#include "Interface/Pages/PageServerSelect.h"
#include "Interface/Pages/PageOptions.h"
#include "Network/ServerConnect.h"
#include "Interface/Pages/TypeSelect.h"
#include "Interface/MissionBriefing.h"
#include "Network/ConnectFlow.h"
#include "GameFlow/GF.h"
#include "Space/SpaceApp.h"
#include "Player.h"
#include "MainCommandHandler.h"
#include "NeuroNet/NNModal.h"
#include "Space/PlayerSpawn.h"
#include "Common/Graphics/FadeToBlack.h"
#include "GameFlow/Thorn/Script.h"
#include "GameFlow/LocationController.h"
#include "GameFlow/NavBar.h"
#include "Common/Audio/SoundConfig.h"
#include "Interface/Win3D.h"

#include "Common/Universe.h"

#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Server/IServerTypes.h"
#include "DACOM/DACOM.h"
#include "Common/FLIDMaker.h"

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

// Helpers local to this file.
namespace
{
    // The previous state's Destroy, as every case of EnterClientState sends it.
    void DestroyPreviousState(IEnvironment* previousState)
    {
        if (previousState != nullptr)
            previousState->Destroy();
    }

    // The space state's Init(0). CLIENT_STATE_SPACE comes here after the loading screen and the
    // previous state's Destroy; CLIENT_STATE_LOAD_GAME comes straight here -- no second loading
    // screen, the previous state already destroyed.
    IEnvironment* InitSpaceStateTail()
    {
        IEnvironment* const space = GetSpaceState();
        if (!space->Init(0))
            return nullptr;
        return space;
    }

    IEnvironment* EnterInGameState(IEnvironment* previousState)
    {
        // The loading screen.
        CLoadingScreen::SetClear(1);
        LoadingScreenStart();
        DestroyPreviousState(previousState);
        return InitSpaceStateTail();
    }

    IEnvironment* EnterMenuState(IEnvironment* previousState)
    {
        // CIntroFocus's Init answer is not tested; CIntroFocus is returned either way.
        DestroyPreviousState(previousState);
        IEnvironment* const intro = GetIntroFocusState();
        intro->Init(0);
        return intro;
    }

    // Into CGF, the base (ENVIRONMENT_GAMEFLOW). CLIENT_STATE_BASE is what
    // ComputeInitialEnvironment and the menu driver return when the player's base is set; it is
    // not a preferences screen.
    IEnvironment* EnterBaseState(IEnvironment* previousState)
    {
        // The loading screen.
        CLoadingScreen::SetClear(1);
        LoadingScreenStart();

        if (Win3DFindByName("NN_Preferences") == nullptr)
            g_NNScreenUp = false;

        // The flag drops to 0 when there is a previous state other than CIntroFocus.
        int fromIntro = 1;
        if (previousState != nullptr)
        {
            if (previousState->GetEnvironmentType() != ENVIRONMENT_INTRO)
                fromIntro = 0;
            previousState->Destroy();
        }
        // CGF's Init always answers true.
        IEnvironment* const gameflow = GetGameflowState();
        if (!gameflow->Init(fromIntro))
            return nullptr;
        return gameflow;
    }

    // Into CMissionBriefing (MissionBriefing.cpp). CLIENT_STATE_MISSION_BRIEFING is what the CGF
    // base frame answers after RequestGameflowMissionBriefing.
    IEnvironment* EnterMissionBriefingState(IEnvironment* previousState)
    {
        CLoadingScreen::SetClear(1);
        LoadingScreenStart();
        DestroyPreviousState(previousState);
        // The briefing's Update draws and presents its own frame, as CGF's does.

        IEnvironment* const briefing = GetMissionBriefingState();
        if (!briefing->Init(0))
            return nullptr;
        return briefing;
    }

    // Restarts the single-player session on g_LoadGameCharacterID. QueueLoadGameCharacter stores
    // that character and queues CLIENT_STATE_LOAD_GAME from the load-game paths.
    IEnvironment* EnterLoadGameState(IEnvironment* previousState)
    {
        CLoadingScreen::SetClear(1);
        LoadingScreenStart();
        // The failure exits below return this same, already destroyed, state, as in the
        // original.
        DestroyPreviousState(previousState);

        ShutdownServerConnection();
        if (!ConnectAndLogin(g_Display.INIPath.Text))
            return previousState;
        if (g_LoginMgr.RequestCharacterInfo() == 0)
            return previousState;

        if (!g_LoginMgr.SelectCharacterByID(g_LoadGameCharacterID))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Selection of character id %s failed\n",
                  "E:\\FL\\Scratch\\Source\\Client\\main.cpp", 0x6fd,
                  g_LoadGameCharacterID.Buffer);
            SetClientQuitRequested(true);
            return previousState;
        }

        // The player's base is set.
        if ((GetPlayerBaseID() & FLIDMaker::ID_VALUE_MASK) != 0)
        {
            IEnvironment* const gameflow = GetGameflowState();
            if (!gameflow->Init(1))
                return nullptr;
            return gameflow;
        }

        // In space: the tail CLIENT_STATE_SPACE shares. The previous state is already gone and the loading
        // screen already up.
        return InitSpaceStateTail();
    }
} // namespace

// The character CLIENT_STATE_LOAD_GAME selects. The CharacterID constructor zeroes its first
// byte; QueueLoadGameCharacter copies a character in.
CharacterID g_LoadGameCharacterID;

// Set to CLIENT_STATE_LOAD_GAME by QueueLoadGameCharacter only; the frame takes it over the
// state's own answer and clears it.
ClientState g_PendingClientStateID = CLIENT_STATE_STAY;

// Retail: 0x005b2c70
void QueueLoadGameCharacter(CharacterID const* charID, bool skipAutosave)
{
    // An empty id does nothing; otherwise queue CLIENT_STATE_LOAD_GAME, copy the id
    // (CharacterID::operator=, COMMON.DLL) and, for the autosave, call
    // IServer::CharacterSkipAutosave -- no server test.
    if (charID->Buffer[0] == 0)
        return;
    g_PendingClientStateID = CLIENT_STATE_LOAD_GAME;
    g_LoadGameCharacterID = *charID;
    if (skipAutosave)
        g_Server->CharacterSkipAutosave(GetPlayerConnectionID());
}

int ConsumePendingClientState(int stateID)
{
    if (g_PendingClientStateID != CLIENT_STATE_STAY)
    {
        stateID = g_PendingClientStateID;
        g_PendingClientStateID = CLIENT_STATE_STAY;
    }
    return stateID;
}

// Retail: 0x005b2a30
IEnvironment* EnterClientState(int stateID, IEnvironment* previousState)
{
    // RefreshLoadingProgress on entry, and again on every way out.
    RefreshLoadingProgress();

    IEnvironment* result = previousState;
    switch (stateID)
    {
    case CLIENT_STATE_QUIT:
        DestroyPreviousState(previousState);
        PostQuitMessage(0);
        result = nullptr;
        break;
    case CLIENT_STATE_SPACE:
        result = EnterInGameState(previousState);
        break;
    case CLIENT_STATE_BASE:
        result = EnterBaseState(previousState);
        break;
    case CLIENT_STATE_DOCKED:
        // The previous state is returned as is; CGF's Slot10 is an empty body.
        GetGameflowState()->Slot10();
        break;
    case CLIENT_STATE_LAUNCHING:
        // The previous state is returned as is; CSpaceApp's Slot10 is empty too.
        GetSpaceState()->Slot10();
        break;
    case CLIENT_STATE_MENU:
        result = EnterMenuState(previousState);
        break;
    case CLIENT_STATE_LOAD_GAME:
        result = EnterLoadGameState(previousState);
        break;
    case CLIENT_STATE_MISSION_BRIEFING:
        result = EnterMissionBriefingState(previousState);
        break;
    default:
        // Any other id returns the previous state.
        break;
    }
    RefreshLoadingProgress();
    return result;
}

// Retail: 0x005b0880
bool IsClientIntroEnvironment()
{
    // Only CIntroFocus answers ENVIRONMENT_INTRO.
    IEnvironment* const current = g_ClientGlobals.CurrentState;
    if (current == nullptr)
        return false;
    return current->GetEnvironmentType() == ENVIRONMENT_INTRO;
}

void CallClientStateUpdateSlot(float deltaSeconds)
{
    IEnvironment* const current = g_ClientGlobals.CurrentState;
    if (current != nullptr)
        current->Update(deltaSeconds);
}
