// The client state machine: entering a state (quit, space, base, menu, load game, mission
// briefing) and the queued load-game request.
//
// The state ids and the entry points are declared in ClientState.h; the IntroFocus state object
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
#include "Interface/Pages/PageCharacterCreate.h"        // PageCharacterCreate (DAT_0067a890)
#include "Interface/Pages/PageCharacterSelect.h"        // PageCharacterSelect (DAT_0067b180)
#include "Interface/Pages/PageCharacterSelectSingle.h" // PageCharacterSelectSingle (DAT_0067ae10)
#include "Interface/Pages/PageServerSelect.h"
#include "Interface/Pages/PageOptions.h"
#include "Network/ServerConnect.h"
#include "Interface/Pages/TypeSelect.h"
#include "Interface/MissionBriefing.h"
#include "Network/ConnectFlow.h"
#include "GameFlow/GF.h"
#include "Space/SpaceApp.h"
#include "Player.h" // GetPlayerBaseIDRetail (FUN_004c4810's DAT_00673358)
#include "MainCommandHandler.h"   // SetClientQuitRequested (DAT_0067ecbd)
#include "NeuroNet/NNModal.h"               // g_NNScreenUp (DAT_0067dcc8)
#include "Space/PlayerSpawn.h"           // ResetMissionOfferAnswerRetail (FUN_004c55b0)
#include "Common/Graphics/FadeToBlack.h"          // SetFadeImmediate / SetFadeTarget (FUN_00412070 / 00412050)
#include "GameFlow/Thorn/Script.h"       // g_GFScriptManager (DAT_0066d2d0)
#include "GameFlow/LocationController.h"     // ResetClientLocationController / EnterClientLocationBase
#include "GameFlow/NavBar.h"                // NavBarDestroy (FUN_00442130)
#include "Common/Audio/SoundConfig.h"           // SetClientAudioMode (FUN_00428030)
#include "Interface/Win3D.h"                  // Win3DFindByName (FUN_0059da10)

#include "Common/Universe.h"        // Universe::get_base_id

#include "Server/Pub.h"
#include "Server/IServer.h"      // IServer (CharacterSkipAutosave)
#include "Server/IServerTypes.h"    // CHARACTER_ID
#include "DACOM/DACOM.h"                  // FDUMP

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

// Helpers local to this file.
namespace
{
    // The previous state's slot 13 as every case of FUN_005b2a30 sends it.
    void DestroyPreviousState(IEnvironment* previousState)
    {
        if (previousState != nullptr)
            previousState->Destroy();
    }

    // LAB_005b2b43: the space state (FUN_0054bd30)->Init(0). Case 2 comes here after the
    // loading screen and the previous state's slot 13; case 7 jumps straight here -- no second
    // loading screen, the previous state already destroyed.
    IEnvironment* InitSpaceStateTail()
    {
        IEnvironment* const space = GetSpaceState();
        if (!space->Init(0))
            return nullptr;
        return space;
    }

    IEnvironment* EnterInGameState(IEnvironment* previousState)
    {
        // FUN_00579280(1), FUN_00579290 -- the loading screen.
        CLoadingScreen::SetClear(1);
        LoadingScreenStart();
        DestroyPreviousState(previousState);
        return InitSpaceStateTail();
    }

    IEnvironment* EnterMenuState(IEnvironment* previousState)
    {
        // FUN_005b2a30 case 6: IntroFocus's Init answer is not tested; IntroFocus is returned
        // either way.
        DestroyPreviousState(previousState);
        IEnvironment* const intro = GetIntroFocusState();
        intro->Init(0);
        return intro;
    }

    // FUN_005b2a30 case 3 -- into GF, the base (FUN_00437420 = DAT_006686a0, environment type
    // 1). Code 3 is what FUN_005b20a0 and the menu driver return when the player's base is set;
    // it is not a preferences screen.
    IEnvironment* EnterBaseState(IEnvironment* previousState)
    {
        // The loading screen (DAT_0067c3b8).
        CLoadingScreen::SetClear(1);
        LoadingScreenStart();

        // FUN_0059da10; DAT_0067dcc8.
        if (Win3DFindByName("NN_Preferences") == nullptr)
            g_NNScreenUp = false;

        // The flag drops to 0 unless the previous state is IntroFocus. Retail keeps the flag in
        // the low byte of its own PreviousState argument slot and pushes that whole dword; GF's
        // Init reads only the low byte, so the port passes 0 / 1.
        int fromIntro = 1;
        if (previousState != nullptr)
        {
            if (previousState->GetEnvironmentType() != ENVIRONMENT_INTRO)
                fromIntro = 0;
            previousState->Destroy();
        }
        // GF's Init (LAB_004372a0) always answers true.
        IEnvironment* const gameflow = GetGameflowState();
        if (!gameflow->Init(fromIntro))
            return nullptr;
        return gameflow;
    }

    // FUN_005b2a30 case 8 -- into MissionBriefing (FUN_0043d560 = DAT_00668774, COL 0x005e88d4).
    // Code 8 is what the GF base frame answers after FUN_00558a30 (RequestGameflowMissionBriefing).
    // The state is MissionBriefing.cpp (vftable 0x005cb094).
    IEnvironment* EnterMissionBriefingState(IEnvironment* previousState)
    {
        CLoadingScreen::SetClear(1);
        LoadingScreenStart();
        DestroyPreviousState(previousState);
        // The briefing's update (LAB_0043d360) draws and presents its own frame, as GF's does.

        IEnvironment* const briefing = GetMissionBriefingState();
        if (!briefing->Init(0))
            return nullptr;
        return briefing;
    }

    // FUN_005b2a30 case 7 -- restart the single-player session on the character in
    // DAT_0067ea78. FUN_005b2c70 stores that character and queues state 7 from the load-game
    // paths.
    IEnvironment* EnterLoadGameState(IEnvironment* previousState)
    {
        CLoadingScreen::SetClear(1);
        LoadingScreenStart();
        // On the failure exits below retail returns this same, already destroyed, state --
        // reproduced.
        DestroyPreviousState(previousState);

        // FUN_005a8260, FUN_005a8960(&DAT_00679d04), FUN_005aa680.
        ShutdownServerConnection();
        if (!ConnectAndLogin(g_Display.m_INIPath.m_Text))
            return previousState;
        if (g_LoginMgr.RequestCharacterInfo() == 0)
            return previousState;

        // FUN_005ab1f0; DAT_0067ecbd is the quit flag.
        if (!g_LoginMgr.SelectCharacterByID(g_LoadGameCharacterID))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Selection of character id %s failed\n",
                  "E:\\FL\\Scratch\\Source\\Client\\main.cpp", 0x6fd,
                  g_LoadGameCharacterID.m_Buffer);
            SetClientQuitRequested(true);
            return previousState;
        }

        // FUN_004c4810: the player's base is set.
        if ((GetPlayerBaseIDRetail() & 0x3fffffff) != 0)
        {
            IEnvironment* const gameflow = GetGameflowState();
            if (!gameflow->Init(1))
                return nullptr;
            return gameflow;
        }

        // In space: the tail case 2 shares. The previous state is already gone and the loading
        // screen already up.
        return InitSpaceStateTail();
    }
} // namespace

// DAT_0067ea78 -- the character state 7 selects. Static init LAB_005b0810 zeroes its first byte
// (the CHARACTER_ID ctor); FUN_005b2c70 (QueueLoadGameCharacter) copies a character in.
CharacterID g_LoadGameCharacterID;

// DAT_0067ecc4 -- written 7 by FUN_005b2c70 only; the frame takes it over the state's own
// answer and clears it.
ClientState g_PendingClientStateID = CLIENT_STATE_STAY;

void QueueLoadGameCharacter(CharacterID const* charID, bool skipAutosave)
{
    // FUN_005b2c70 (cdecl): an empty id does nothing; otherwise queue state 7, copy the id
    // (CHARACTER_ID::operator=, COMMON.DLL) and, for the autosave, IServer::CharacterSkipAutosave
    // (+0x60) -- no server test.
    if (charID->m_Buffer[0] == 0)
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

IEnvironment* EnterClientState(int stateID, IEnvironment* previousState)
{
    // FUN_005b2a30 (cdecl). RefreshLoadingProgress on entry, and again on every way out.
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
        // The previous state is returned as is; GF's slot 10 is 0x00401e90, an empty body.
        GetGameflowState()->Slot10();
        break;
    case CLIENT_STATE_LAUNCHING:
        // The previous state is returned as is; SpaceApp's slot 10 is 0x00401e90 too.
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

bool IsClientIntroEnvironment()
{
    // FUN_005b0880. Only IntroFocus answers 2.
    IEnvironment* const current = g_Client.currentState;
    if (current == nullptr)
        return false;
    return current->GetEnvironmentType() == ENVIRONMENT_INTRO;
}

void CallClientStateUpdateSlot(float deltaSeconds)
{
    IEnvironment* const current = g_Client.currentState;
    if (current != nullptr)
        current->Update(deltaSeconds);
}
