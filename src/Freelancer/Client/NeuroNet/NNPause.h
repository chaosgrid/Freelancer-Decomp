// The in-game pause window raised by USER_PAUSE through NNPauseOpen: a title and up to five
// buttons whose actions DoAction runs.
//
// Retail: freelancer.exe, Client\nn\NN_Pause.cpp, class NN_Pause.

#pragma once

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
    CNNPause();
    ~CNNPause() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // USER_CANCEL, USER_ENTER and USER_PAUSE resume the game.
    bool OnEvent(unsigned msgID) override;

    // Carry out a button's action.
    void DoAction(int action);
    // Close at once: resume, release the mouse, delete the window. Caller: the exit dialog's
    // Create.
    void CloseNow();

private:
    // The software-cursor draw flag saved when the window opened.
    unsigned char m_CursorDrawFlag;
    // Update deletes the window (set when the confirm dialog answered yes).
    unsigned char m_ClosePending;
    CWinControl* m_Title;
    CWireButtonControl* m_ButtonBox[5];
    CWinControl* m_ButtonText[5];
    // The action of each button; unused rows are PAUSE_ACTION_NONE.
    PauseAction m_ButtonAction[5];

private:
    // The tail every closing path shares: resume, release the mouse, delete the window.
    void ResumeAndDelete();
};

// Opens the pause window unless a NeuroNet screen is up, the server tick is held, the location
// is in transition or the software cursor is shown in space with no player object; one live
// NN_Pause at most. Caller: the key-command handler on USER_PAUSE.
void NNPauseOpen();
