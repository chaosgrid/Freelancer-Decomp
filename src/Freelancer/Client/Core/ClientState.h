// The client state machine: the state ids, the function that enters a state, and the access to
// the state objects.
//
// The state objects are IEnvironment classes (IEnvironment.h). The callers store the
// answer of a state's Update in g_Client.currentState.
//
// Retail: freelancer.exe, Client\main.cpp.

#pragma once

#include "IEnvironment.h"

// Retail client state machine FUN_005b2a30 / DAT_0067ecac. The state objects are IEnvironment
// classes (IEnvironment.h): FUN_0054bd30 SpaceApp, FUN_00437420 = DAT_006686a0 GF (the
// base, COL 0x005e8734), FUN_00575430 IntroFocus (Interface/Pages/MenuNavState.h),
// FUN_0043d560 = DAT_00668774 MissionBriefing (COL 0x005e88d4).
// 1 quit, 2 space Init(0), 3 GF Init(from intro), 4 GF slot 10 (state kept), 5 space slot 10
// (state kept), 6 IntroFocus Init(0), 7 reconnect on DAT_0067ea78 then GF Init(1) or space
// Init(0), 8 MissionBriefing Init(0) (MissionBriefing.cpp). The callers store the answer in
// DAT_0067ecac (g_Client.currentState).

enum ClientState : int
{
    CLIENT_STATE_STAY = 0,             // an Update answer: keep the current state
    CLIENT_STATE_QUIT = 1,
    CLIENT_STATE_SPACE = 2,
    CLIENT_STATE_BASE = 3,
    CLIENT_STATE_DOCKED = 4,           // space's answer when the player's ship docks; GF slot 10, state kept
    CLIENT_STATE_LAUNCHING = 5,        // the base frame's answer once a launch script starts; space slot 10, state kept
    CLIENT_STATE_MENU = 6,             // IntroFocus
    CLIENT_STATE_LOAD_GAME = 7,
    CLIENT_STATE_MISSION_BRIEFING = 8,
};
IEnvironment* EnterClientState(int stateID, IEnvironment* previousState = nullptr);

// DAT_0067ea78 -- the character state 7 reconnects with (written by FUN_005b2c70).
struct CharacterID;
extern CharacterID g_LoadGameCharacterID;
// DAT_0067ecc4 -- a state id the frame enters instead of the current state's answer.
extern ClientState g_PendingClientStateID;
// FUN_005b2c70 (cdecl) -- a non-empty CharId: DAT_0067ecc4 = 7, DAT_0067ea78 = *CharId, and with
// bSkipAutosave IServer::CharacterSkipAutosave. Called from the load-game paths (NN_LoadSave).
void QueueLoadGameCharacter(CharacterID const* charID, bool skipAutosave);
// Inlined in the frame: a queued state (DAT_0067ecc4) replaces StateId and is cleared.
int ConsumePendingClientState(int stateID);

// The call NN_Prompt's modal loops and ServerFilterDialog's inline: DAT_0067ecac->Update (slot
// 14) with the frame time when there is a state, the answer dropped.
void CallClientStateUpdateSlot(float deltaSeconds);

// FUN_005b0880: the current state is the intro menu (GetEnvironmentType() == 2). The types:
// 0 space, 1 GF, 2 IntroFocus, 3 MissionBriefing.
bool IsClientIntroEnvironment();
