// The "quit Freelancer?" confirmation box, raised by SC_CLOSE and Alt+F4 through NNExitOpen.
//
// Retail: freelancer.exe, class NN_Exit.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <stddef.h>

typedef void (*NNDialogResultFn)(void* arg, int result);

class CNNExit : public CWinControl, public CEventHandler
{
public:
    CNNExit();
    ~CNNExit() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    bool OnEvent(unsigned msgID) override;

    void SetImmediate(unsigned char value) { m_Immediate = value; }

private:
    // The result callback (arg, result): 0 = quit confirmed, 1 = cancelled.
    NNDialogResultFn m_ResultFn;
    void* m_ResultArg;
    // Update closes at once (NNExitOpen's argument).
    unsigned char m_Immediate;
    // The software-cursor draw flag NNModalPauseGame returns.
    unsigned char m_CursorDrawFlag;
    CWinControl* m_ExitText;
    CWinControl* m_ButtonBox[2];
    CWinControl* m_ButtonText[2];

private:
    // The close sequence every exit path shares: NNModalResumeGame(m_CursorDrawFlag), the
    // callback with result, ReleaseMouse, then the window tree deleted.
    void Close(int result);
};

// The player's ship is gone: a MISSION_MSG_SHIP_LOST mission message to the story star whose
// FmtStr is the bare ids 0x723. Caller: the space state's frame, once per loss (SpaceApp.cpp).
void NNExitPostShipLostMessage();

// Unless an NN_Exit is registered, build one through the factory, centre it (SetProperty
// WIN_PROP_PLACE_AT_OFFSET with {0,0,0}), store immediate and capture the mouse.
void NNExitOpen(bool immediate);
