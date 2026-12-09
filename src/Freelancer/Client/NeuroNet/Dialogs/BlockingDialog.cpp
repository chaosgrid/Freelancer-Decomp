// The input blocker of WaitForServerResponse and its window factory. See BlockingDialog.h.
//
// Retail: freelancer.exe, class BlockingDialog.

#include "BlockingDialog.h"

#include "Core/FrameTimer.h"
#include "Common/Mouse.h"
#include "NeuroNet/NNModal.h"
#include "Space/Letterbox.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DRenderables.h"
#include "Interface/WinFactory.h"

// Retail DAT_0066db9c -- WINFACTORY<BlockingDialog> static (LAB_00472150).
CWinfactory<CBlockingDialog> g_BlockingDialogFactory("BlockingDialog");

CBlockingDialog::CBlockingDialog()
    : CursorDrawFlag(1)
{
    // Inlined in FUN_004747c0.
    PushClientTimingPause();
    g_ModalCaptureCount = g_ModalCaptureCount + 1;
}

// Retail: 0x00474420
CBlockingDialog::~CBlockingDialog()
{
    g_ModalCaptureCount = g_ModalCaptureCount - 1;
    Win3DSetKeyFocus(nullptr);
    PopClientTimingPause();
}

// Retail: 0x00474490
bool CBlockingDialog::Create(CWin3D* newParent, void* data)
{
    MouseSetCursor("Arrow", false);

    DrawLayer = 0x64;
    DrawSubLayer = 6;
    CursorDrawFlag = NNModalPauseGame();
    Win3DSetKeyFocus(this);
    HalfExtents = {2.0f, 2.0f, 0.0f};

    return CWin3D::Create(newParent, data);
}

// Retail: 0x00488960
void CBlockingDialog::Draw()
{
    Win3DFlushBeforeOverlayDraw();
    CWinControl::Draw();
}

// Retail: 0x00474520
void BlockingDialogOpen()
{
    if (Win3DFindByClassName("BlockingDialog") != nullptr)
        return;
    CWin3D* const created =
        WinFactoryCreate("BlockingDialog", "BlockingDialog", nullptr, nullptr);
    if (created == nullptr)
        return;
    CBlockingDialog* const dialog = static_cast<CBlockingDialog*>(created);
    Vector const zero = {0.0f, 0.0f, 0.0f};
    dialog->SetProperty(WIN_PROP_PLACE_AT_OFFSET, reinterpret_cast<uintptr_t>(&zero), 0);
    dialog->CaptureMouse();
}

// Retail: 0x00474590
void BlockingDialogClose()
{
    CWin3D* const found = Win3DFindByClassName("BlockingDialog");
    if (found == nullptr)
        return;
    CBlockingDialog* const dialog = static_cast<CBlockingDialog*>(found);
    if (IsLetterboxVisible())
        dialog->CursorDrawFlag = 0;
    NNModalResumeGame(dialog->CursorDrawFlag);
    dialog->ReleaseMouse();
    CWin3D::DeleteTree(dialog);
}
