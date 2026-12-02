// The invisible input blocker that WaitForServerResponse raises around its multiplayer server
// pump. It draws nothing; while it is up it holds the key focus, the mouse capture and the client
// timing pause.
//
// WaitForServerResponse is FUN_005a89b0; FUN_00474520 raises the dialog before the pump loop and
// FUN_00474590 drops it after.
//
// Retail: freelancer.exe, class BlockingDialog.

#pragma once

// WINFACTORY<BlockingDialog> DAT_0066db9c: static init LAB_00472150, Create FUN_004747c0
// (operator_new(0x330)).
//
// vftable 0x005d08e4 (45 slots), scalar deleting dtor FUN_00474400. No Event::Handler face;
// slot 42 stays WinControl's FUN_005a13c0.
//
// Layout:
//   +0x000 WinControl (0x32c)
//   +0x32c software-cursor draw flag: 1 from the factory, then FUN_004a7670's result
//   size 0x330

#include "Interface/wincontrol_base.h"

#include <stddef.h>

class CBlockingDialog : public CWinControl  // retail: BlockingDialog
{
public:
    // Inlined into FUN_004747c0.
    CBlockingDialog();
    // FUN_00474420
    ~CBlockingDialog() override;

    // slot 9 FUN_00474490
    bool Create(CWin3D* newParent, void* data) override;
    // slot 13 FUN_00488960
    void Draw() override;

    unsigned char m_CursorDrawFlag; // +0x32c
    unsigned char Pad32d[3];       // +0x32d
};

static_assert(sizeof(CBlockingDialog) == 0x330,
              "retail CBlockingDialog is 0x330 bytes (operator_new 004747d8)");
static_assert(offsetof(CBlockingDialog, m_CursorDrawFlag) == 0x32c, "CBlockingDialog +0x32c");

// FUN_00474520 (cdecl) -- unless one is registered, build a BlockingDialog, send it SetProperty
// 0x42 with {0,0,0} (WinControl's switch ignores 0x42) and capture the mouse.
void BlockingDialogOpen();
// FUN_00474590 (cdecl) -- close the registered BlockingDialog, if any. While the letterbox is
// visible (FUN_0041a3e0) the saved cursor flag is dropped to 0 first.
void BlockingDialogClose();
