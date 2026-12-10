// Shared state and entry points of the NeuroNet system: the pause and resume pair of the modal
// dialogs, the CNNMainButton, arrival-text and mission-message singletons and their helpers,
// NNSystemInit and NNSystemShutdown, and the raw-float helper of the dialogs' layouts.
//
// Retail: freelancer.exe, the NeuroNet system functions around NN_Pause and NN_MainButton.

#pragma once

#include "Math/Math3D.h"

// The pause/resume pair every NeuroNet modal dialog (NN_Exit, NN_NetworkOperation, NN_Error,
// BlockingDialog) brackets itself with. NN_Prompt does not: neither its constructor, destructor,
// Create nor any close path calls them.

// Pauses the client server tick, then remembers the software-cursor draw flag, forces it on and
// returns the remembered value. The dialogs keep the result in a byte of their own and hand it
// back to NNModalResumeGame.
unsigned char NNModalPauseGame();

// Resumes the client server tick, then restores the cursor draw flag to cursorDrawFlag.
void NNModalResumeGame(unsigned char cursorDrawFlag);

// Raised by the NeuroNet windows while one of them holds the screen and tested by the code that
// must stay out of the way then (NNMainButtonOnUnclaimedMouse, CNNPause, ...). The space
// teardown clears it, and the ship's jump states also write it (set on entering jump state 1,
// cleared on leaving state 5, in CClientShipGameobj::SetJumpState).
extern bool g_NNScreenUp;

// The CNNMainButton singleton (class in NNMainButton.h). Set by its constructor and cleared by
// its destructor; NNSystemInit makes it, NNSystemShutdown deletes it.
class CNNMainButton;
class CWinControl;
extern CNNMainButton* g_NNMainButton;

// The NeuroNet system: when CNNMainButton does not exist yet, clears g_NNStoryStarKeepPending,
// makes the KnowledgeMap and InfocardMap singletons, makes NN_MainButton through the WinFactory
// when createMainButton, and runs NNVoiceInit. Callers: the game flow's first frame, the
// MissionBriefing state and the space init.
void NNSystemInit(bool createMainButton);

// Destroys and deletes CNNMainButton, hides the trade window, frees the KnowledgeMap and
// InfocardMap, tears down the arrival caption, resets the story star and destroys the
// CNNMissionMessage window. Callers: the game flow's Destroy, the MissionBriefing state, the
// space teardown and the client teardown.
void NNSystemShutdown();

// The CNNMissionMessage window (NNMissionMessage.h); its constructor sets it, its destructor
// clears it.
extern CWinControl* g_NNMissionMessage;

// With a CNNMissionMessage window: clears g_NNScreenUp and deletes the window's subtree.
void NNMissionMessageDestroy();

// Cleared by NNSystemInit, set by the story star's button dispatcher; while set StoryStarReset
// keeps the story star's pending list (NNStoryStar.cpp).
extern unsigned char g_NNStoryStarKeepPending;

// Null when there is no CNNMainButton, else the icon button of panel panelID. Caller:
// CNNInventory.
CWinControl* NNMainButtonGetPanelButton(int panelID);

// The CNNArrivalText singleton, set by its constructor and cleared by its destructor. Class and
// factory in NNArrivalText.h / NNArrivalText.cpp.
class CNNArrivalText;
extern CNNArrivalText* g_NNArrivalText;

// Makes the NN_ArrivalText window through the WinFactory when there is none, then
// ShowSystemArrival(false) on it. Caller: the ship's jump state 5 for the player's character.
// The other entry points are in NNArrivalText.h.
void NNArrivalTextShow();

// CNNMainButton::ClosePanel when there is a main button. Called by the NeuroNet windows' Create
// bodies (NN_Exit, ...) before they build their controls.
void NNMainButtonOnModalOpen();

// CNNMainButton::SetPanelOrigin when there is a main button: the three floats become the origin
// of panel panelID. Called by CNNInventory, among others from its destructor.
void NNMainButtonSetPanelOrigin(int panelID, Vector const* origin);

// Whether the main button exists and has a panel open.
bool NNMainButtonHasActivePanel();

// The mouse message nobody else claimed (WM_LBUTTONDOWN for an unclaimed left press). With the
// cursor drawn and no NeuroNet screen up: in space it goes to the mouse-flight hook
// OnMouseFlightRawMessage; docked, with the main button idle, it shows the "click on characters
// and buttons" hint and voice line.
void NNMainButtonOnUnclaimedMouse(unsigned msg, unsigned wParam, unsigned lParam);

// A dword kept in a float slot, bit for bit: NavBar.cpp's room-button offset table carries four
// of the original's pointer values past its last row.
inline float NNFloatBits(unsigned bits)
{
    union
    {
        unsigned u;
        float f;
    } value;
    value.u = bits;
    return value.f;
}
