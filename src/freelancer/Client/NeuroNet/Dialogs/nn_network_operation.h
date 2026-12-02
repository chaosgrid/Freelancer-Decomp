// The "waiting for the server" notice that WaitForServerResponse raises while a multiplayer
// connect is pending (FUN_00473ad0 / FUN_00473b60 / FUN_00473be0).
//
// RTTI NN_NetworkOperation : WinControl, Event::Handler.
//
// Retail: freelancer.exe, class NN_NetworkOperation.

#pragma once

// WINFACTORY<NN_NetworkOperation> DAT_0066dbc8 "NN_NetworkOperation": static init LAB_00472120
// (FUN_00474600 + atexit LAB_00472140 -> FUN_00579380), Create FUN_00474670
// (operator_new(0x340)).
//
// vftable 0x005d0554 (45 slots) -- WinControl's with these overrides:
//   0 FUN_00472180 (scalar deleting dtor around FUN_004721a0), 9 FUN_00472230 Create,
//   13 FUN_00488960 Draw (FUN_0045a9f0, then WinControl::Draw -- shared by the NN dialogs),
//   20 LAB_00472450 KeyEvent, 42 LAB_00472390 SetProperty.
// Event::Handler face +0x32c vftable 0x005d0540 (LAB_004723d0).
//
// Layout:
//   +0x000 WinControl (0x32c), +0x32c Event::Handler vptr
//   +0x330 result callback, cdecl (Arg, Result) -- only ever called with 0
//   +0x334 callback argument
//   +0x338 software-cursor draw flag saved by FUN_004a7670
//   +0x33c m_ExitText (TextControl)
//   size 0x340

#include "Interface/event_handler.h"
#include "NeuroNet/Dialogs/nn_exit.h" // NNDialogResultFn
#include "Interface/wincontrol_base.h"

#include <stddef.h>

class CNNTextControl;

class CNNNetworkOperation : public CWinControl, public CEventHandler
{
public:
    // Inlined into FUN_00474670: also FUN_0042d6c0 and ++DAT_0067dccc.
    CNNNetworkOperation();
    // FUN_004721a0
    ~CNNNetworkOperation() override;

    // slot 9 FUN_00472230
    bool Create(CWin3D* newParent, void* data) override;
    // slot 13 FUN_00488960
    void Draw() override;
    // slot 20 LAB_00472450
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    // slot 42 LAB_00472390
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Event::Handler face, LAB_004723d0
    bool OnEvent(unsigned msgID) override;

    NNDialogResultFn m_ResultFn;    // +0x330
    void* m_ResultArg;               // +0x334
    unsigned char m_CursorDrawFlag; // +0x338
    unsigned char Pad339[3];       // +0x339
    CNNTextControl* m_ExitText;       // +0x33c

    // Port-only helper for the close retail inlines at 0x004723e3, 0x00472463 and in
    // FUN_00473b60: resume, the callback with 0, release the mouse, delete the window.
    void Close();
};

static_assert(sizeof(CNNNetworkOperation) == 0x340,
              "retail NN_NetworkOperation is 0x340 bytes (operator_new 00474688)");
static_assert(offsetof(CNNNetworkOperation, m_ResultFn) == 0x330, "NN_NetworkOperation +0x330");
static_assert(offsetof(CNNNetworkOperation, m_CursorDrawFlag) == 0x338, "NN_NetworkOperation +0x338");
static_assert(offsetof(CNNNetworkOperation, m_ExitText) == 0x33c, "NN_NetworkOperation +0x33c");

// FUN_00473ad0 (cdecl) -- unless one is registered, build an NN_NetworkOperation, centre it
// (SetProperty 0x42 with {0,0,0}), set its text to Ids (SetProperty 0x1e) and capture the mouse.
void NNNetworkOperationOpen(unsigned ids);
// FUN_00473b60 (cdecl) -- close the registered NN_NetworkOperation, if any: the same sequence as
// its own cancel path, callback included.
void NNNetworkOperationClose();
// FUN_00473be0 (cdecl) -- FUN_0059d9c0("NN_NetworkOperation") != 0.
bool NNNetworkOperationIsOpen();
