// The client state machine: the state ids, the function that enters a state, and the access to
// the state objects.
//
// The state objects are IEnvironment classes (IEnvironment.h). The callers store the
// answer of a state's Update in g_ClientGlobals.CurrentState.
//
// Retail: freelancer.exe, Client\main.cpp.

#pragma once

#include "IEnvironment.h"

// The state objects: CSpaceApp, CGF (the base), CIntroFocus (Interface/Pages/MenuNavState.h) and
// CMissionBriefing (MissionBriefing.cpp). EnterClientState per id: QUIT quits, SPACE space
// Init(0), BASE CGF Init(from intro), DOCKED CGF Slot10 (state kept), LAUNCHING space Slot10
// (state kept), MENU CIntroFocus Init(0), LOAD_GAME reconnect on g_LoadGameCharacterID then CGF
// Init(1) or space Init(0), MISSION_BRIEFING CMissionBriefing Init(0). The callers store the
// answer in g_ClientGlobals.CurrentState.

enum ClientState : int
{
    CLIENT_STATE_STAY = 0,             // an Update answer: keep the current state
    CLIENT_STATE_QUIT = 1,
    CLIENT_STATE_SPACE = 2,
    CLIENT_STATE_BASE = 3,
    CLIENT_STATE_DOCKED = 4,           // space's answer when the player's ship docks; CGF Slot10, state kept
    CLIENT_STATE_LAUNCHING = 5,        // the base frame's answer once a launch script starts; space Slot10, state kept
    CLIENT_STATE_MENU = 6,             // CIntroFocus
    CLIENT_STATE_LOAD_GAME = 7,
    CLIENT_STATE_MISSION_BRIEFING = 8,
};
IEnvironment* EnterClientState(int stateID, IEnvironment* previousState = nullptr);

// The character CLIENT_STATE_LOAD_GAME reconnects with (written by QueueLoadGameCharacter).
struct CharacterID;
extern CharacterID g_LoadGameCharacterID;
// A state id the frame enters instead of the current state's answer.
extern ClientState g_PendingClientStateID;
// A non-empty charID: g_PendingClientStateID = CLIENT_STATE_LOAD_GAME, g_LoadGameCharacterID =
// *charID, and with skipAutosave IServer::CharacterSkipAutosave. Called from the load-game paths
// (NN_LoadSave).
void QueueLoadGameCharacter(CharacterID const* charID, bool skipAutosave);
// Inlined in the frame: a queued state (g_PendingClientStateID) replaces stateID and is cleared.
int ConsumePendingClientState(int stateID);

// The call NN_Prompt's modal loops and ServerFilterDialog's inline: g_ClientGlobals.CurrentState->Update
// with the frame time when there is a state, the answer dropped.
void CallClientStateUpdateSlot(float deltaSeconds);

// The current state is the intro menu (GetEnvironmentType() == ENVIRONMENT_INTRO).
bool IsClientIntroEnvironment();
