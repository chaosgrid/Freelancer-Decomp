// The input blocker of WaitForServerResponse and its window factory. See nn_blocking_dialog.h.
//
// Retail: freelancer.exe, class BlockingDialog.

#include "NeuroNet/Dialogs/nn_blocking_dialog.h"

#include "Core/globals.h"            // PushClientTimingPause / PopClientTimingPause
#include "Common/mouse.h"      // MouseSetCursor (FUN_0041dde0)
#include "NeuroNet/nn_modal.h"
#include "Space/space_letterbox.h"    // IsLetterboxVisible (FUN_0041a3e0)
#include "Interface/win3d.h"
#include "Interface/win3d_renderables.h"  // Win3DFlushBeforeOverlayDraw (FUN_0045a9f0)
#include "Interface/win_factory.h"

// Retail DAT_0066db9c -- WINFACTORY<BlockingDialog> static (LAB_00472150).
CWinfactory<CBlockingDialog> g_BlockingDialogFactory("BlockingDialog");

CBlockingDialog::CBlockingDialog()
    : m_CursorDrawFlag(1)
{
    // Inlined in FUN_004747c0.
    PushClientTimingPause();                      // FUN_0042d6c0
    g_ModalCaptureCount = g_ModalCaptureCount + 1; // DAT_0067dccc
}

CBlockingDialog::~CBlockingDialog()
{
    // FUN_00474420.
    g_ModalCaptureCount = g_ModalCaptureCount - 1;
    Win3DSetKeyFocus(nullptr);
    PopClientTimingPause();
}

bool CBlockingDialog::Create(CWin3D* newParent, void* data)
{
    // FUN_00474490.
    MouseSetCursor("Arrow", false); // FUN_0041dde0

    m_DrawLayer = 0x64;
    m_DrawSubLayer = 6;
    m_CursorDrawFlag = NNModalPauseGame();
    Win3DSetKeyFocus(this);
    m_HalfExtents = {2.0f, 2.0f, 0.0f};

    return CWin3D::Create(newParent, data); // FUN_004b5060
}

void CBlockingDialog::Draw()
{
    // FUN_00488960.
    Win3DFlushBeforeOverlayDraw(); // FUN_0045a9f0
    CWinControl::Draw();            // FUN_005a0760
}

void BlockingDialogOpen()
{
    // FUN_00474520.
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

void BlockingDialogClose()
{
    // FUN_00474590.
    CWin3D* const found = Win3DFindByClassName("BlockingDialog");
    if (found == nullptr)
        return;
    CBlockingDialog* const dialog = static_cast<CBlockingDialog*>(found);
    if (IsLetterboxVisible())
        dialog->m_CursorDrawFlag = 0;
    NNModalResumeGame(dialog->m_CursorDrawFlag);
    dialog->ReleaseMouse();
    CWin3D* child = dialog->childHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->nextSibling;
        Win3DDeleteTree(child);
        child = next;
    }
    dialog->Destroy();
    delete dialog;
}
