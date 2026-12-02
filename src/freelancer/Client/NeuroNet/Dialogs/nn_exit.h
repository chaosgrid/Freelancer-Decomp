// The "quit Freelancer?" confirmation box, raised by SC_CLOSE and Alt+F4 (FUN_00471f30).
//
// Retail: freelancer.exe, class NN_Exit.

#pragma once

// WINFACTORY<NN_Exit> DAT_0066db08 "NN_Exit": static init LAB_00471740 (FUN_00471fb0 + atexit
// LAB_00471760 -> FUN_00579380), Create FUN_00472020 (operator_new(0x350)).
//
// vftable 0x005d035c (45 slots), scalar deleting dtor FUN_00471770. IDataViewOwner face +0x7c vftable 0x005d0350; Event::Handler face +0x32c vftable 0x005d0348
// (LAB_00471b90).
//
// Layout:
//   +0x000 WinControl (0x32c)
//   +0x32c Event::Handler vptr
//   +0x330 result callback, cdecl (Arg, Result): 0 = quit confirmed, 1 = cancelled
//   +0x334 callback argument
//   +0x338 bImmediate -- Update closes at once (FUN_00471f30's argument)
//   +0x339 software-cursor draw flag saved by FUN_004a7670
//   +0x33c m_ExitText (TextControl), +0x340 ExitButtonBox0/1 (WireButtonControl),
//   +0x348 ExitButtonText0/1 (TextControl)
//   size 0x350

#include "Interface/event_handler.h"
#include "Interface/wincontrol_base.h"

#include <stddef.h>

typedef void (*NNDialogResultFn)(void* arg, int result);

class CNNExit : public CWinControl, public CEventHandler
{
public:
    // Inlined into FUN_00472020: WinControl ctor, then +0x330 / +0x334 / +0x338 = 0.
    CNNExit();
    // FUN_00471790
    ~CNNExit() override;

    // slot 9 FUN_00471810
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 FUN_00471e00
    void Update() override;
    // slot 13 FUN_00471b60
    void Draw() override;
    // slot 42 LAB_00471cb0
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Event::Handler face, LAB_00471b90
    bool OnEvent(unsigned msgID) override;

    NNDialogResultFn m_ResultFn;   // +0x330
    void* m_ResultArg;              // +0x334
    unsigned char m_Immediate;     // +0x338
    unsigned char m_CursorDrawFlag; // +0x339
    unsigned char Pad33a[2];      // +0x33a
    CWinControl* m_ExitText;         // +0x33c
    CWinControl* m_ButtonBox[2];     // +0x340
    CWinControl* m_ButtonText[2];    // +0x348

private:
    // The close sequence every exit path shares: FUN_004a7690(+0x339), the callback with
    // Result, slot 33 ReleaseMouse, FUN_0043d2a0 on every child, slot 10 Destroy, delete.
    void Close(int result);
};

static_assert(sizeof(CNNExit) == 0x350, "retail NN_Exit is 0x350 bytes (operator_new 00472039)");
static_assert(offsetof(CNNExit, m_ResultFn) == 0x330, "NN_Exit +0x330 callback");
static_assert(offsetof(CNNExit, m_Immediate) == 0x338, "NN_Exit +0x338 immediate");
static_assert(offsetof(CNNExit, m_ExitText) == 0x33c, "NN_Exit +0x33c ExitText");
static_assert(offsetof(CNNExit, m_ButtonBox) == 0x340, "NN_Exit +0x340 button boxes");
static_assert(offsetof(CNNExit, m_ButtonText) == 0x348, "NN_Exit +0x348 button texts");

// FUN_00471e80 (cdecl) -- the player's ship is gone: a mission message of kind 5 (the story star,
// FUN_004b9c60) whose FmtStr is the bare ids 0x723. Caller: the space state's frame, once per
// loss (space_app.cpp, latched in its +0x09).
void NNExitPostShipLostMessage();

// FUN_00471f30 (cdecl) -- unless an NN_Exit is registered, build one through the factory, centre
// it (SetProperty 0x42 with {0,0,0}), store bImmediate at +0x338 and capture the mouse.
void NNExitOpen(bool immediate);
