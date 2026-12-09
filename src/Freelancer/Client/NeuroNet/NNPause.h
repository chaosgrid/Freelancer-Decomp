// The in-game pause window raised by USER_PAUSE (0x14) through FUN_004a75c0: a title and up to
// five buttons whose actions (1 to 7) DoAction runs.
//
// RTTI NN_Pause : WinControl, Event::Handler.
//
// Retail: freelancer.exe, Client\nn\NN_Pause.cpp, class NN_Pause.

#pragma once

// WINFACTORY<NN_Pause> DAT_00672144 "NN_Pause": static init LAB_004a6ad0 (ctor FUN_004a76b0,
// atexit LAB_004a6af0 -> FUN_00579380), Create FUN_004a7720 (operator_new(0x374), the ctor
// inlined).
//
// vftable 0x005d462c (45 slots, COL 0x005eb86c) -- WinControl's with these overrides:
//   0 FUN_004a6b00 (scalar deleting dtor around FUN_004a6b20), 9 FUN_004a6ba0 Create,
//   11 LAB_004a70d0 Update, 13 FUN_00488960 Draw (the body NN_Error / NN_NetworkOperation
//   share), 23 LAB_004a70a0, 42 LAB_004a7130 SetProperty.
// IDataViewOwner face +0x7c vftable 0x005d461c; Event::Handler face +0x32c vftable 0x005d4614
// (LAB_004a7070).
//
// Layout:
//   +0x000 WinControl (0x32c)
//   +0x32c Event::Handler vptr
//   +0x330 software-cursor draw flag saved when the window opened (FUN_0041dd90)
//   +0x331 close pending -- Update deletes the window (set when NN_Confirm answered yes)
//   +0x334 PauseTitle (TextControl)
//   +0x338 PauseButtonBox0..4 (WireButtonControl), +0x34c PauseButtonText0..4 (TextControl),
//   +0x360 the action of each button (1..7, see DoAction); unused rows are all zero
//   size 0x374

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <stddef.h>

class CWireButtonControl;

// CNNPause::m_ButtonAction values (see DoAction). The captions of the buttons are IDS 0x71d ..
// 0x725 and 0x752.
enum PauseAction
{
    PAUSE_ACTION_NONE = 0,         // an unused button slot
    PAUSE_ACTION_RESUME = 1,
    PAUSE_ACTION_SAVE = 2,
    PAUSE_ACTION_LOAD = 3,
    PAUSE_ACTION_OPTIONS = 4,     // opens NN_Preferences
    PAUSE_ACTION_MAIN_MENU = 5,    // "Quit to the main menu?" (IDS 0x75b, as NN_LoadSave's confirm)
    PAUSE_ACTION_EXIT_GAME = 6,    // posts USER_EXIT_GAME
    PAUSE_ACTION_LEAVE_SERVER = 7  // multiplayer: "leave the server?" (IDS 0x76b), menu to server select
};

class CNNPause : public CWinControl, public CEventHandler
{
public:
    // Inlined into FUN_004a7720.
    CNNPause();
    ~CNNPause() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Event::Handler face, LAB_004a7070 (RET 4)
    bool OnEvent(unsigned msgID) override;

    // Carry out a button's action.
    void DoAction(int action);
    // FUN_004a7560 (thiscall) -- close at once: resume, release the mouse, delete the window.
    // Caller: NN_Exit::Create 0x00471844.
    void CloseNow();

private:
    unsigned char m_CursorDrawFlag;
    unsigned char m_ClosePending;
    CWinControl* m_Title;
    CWireButtonControl* m_ButtonBox[5];
    CWinControl* m_ButtonText[5];
    PauseAction m_ButtonAction[5];

private:
    // Port-only helper for the tail every closing path inlines (0x004a7222 and the copies after
    // it): resume (FUN_004a7690), release the mouse, delete the window.
    void ResumeAndDelete();
};

// FUN_004a75c0 (cdecl) -- open the pause window unless a NeuroNet screen is up (DAT_0067dcc8),
// the server tick is held (FUN_0042d730), the room camera sequence runs (DAT_00668761) or the
// software cursor is shown in space with no player object; one live NN_Pause at most.
// Caller: the key-command handler LAB_005b2440 case USER_PAUSE (0x005b2466).
void NNPauseOpen();
