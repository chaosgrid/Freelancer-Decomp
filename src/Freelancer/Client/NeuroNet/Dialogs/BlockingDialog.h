// The invisible input blocker that WaitForServerResponse raises around its multiplayer server
// pump. It draws nothing; while it is up it holds the key focus, the mouse capture and the client
// timing pause.
//
// BlockingDialogOpen raises the dialog before the pump loop and BlockingDialogClose drops it
// after.
//
// Retail: freelancer.exe, class BlockingDialog.

#pragma once

#include "Interface/WinControl.h"

#include <stddef.h>

class CBlockingDialog : public CWinControl  // retail: BlockingDialog
{
public:
    CBlockingDialog();
    ~CBlockingDialog() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;


    // The software-cursor draw flag: 1 at construction, then NNModalPauseGame's result.
    unsigned char CursorDrawFlag;
};

// Unless one is registered, build a BlockingDialog, send it SetProperty
// WIN_PROP_PLACE_AT_OFFSET with {0,0,0} (WinControl's switch ignores it) and capture the mouse.
void BlockingDialogOpen();
// Close the registered BlockingDialog, if any. While the letterbox is visible the saved cursor
// flag is dropped to 0 first.
void BlockingDialogClose();
