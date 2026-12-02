// The waiting-for-server notice: building it and its Draw, key and property handling. See
// nn_network_operation.h.
//
// Retail: freelancer.exe, class NN_NetworkOperation.

#include "NeuroNet/Dialogs/nn_network_operation.h"

#include "Common/Fonts/font_string.h"        // FontString (+0x28 m_LayoutGen, +0x30 m_MultiLine)
#include "Core/globals.h"            // PushClientTimingPause / PopClientTimingPause
#include "Interface/event_handler.h"
#include "Common/mouse.h"      // MouseSetCursor (FUN_0041dde0)
#include "NeuroNet/nn_modal.h"
#include "NeuroNet/Controls/nn_text_control.h"    // CNNTextControl::GetFontString (+0x334)
#include "Interface/win3d.h"
#include "Interface/win3d_renderables.h"  // Win3DFlushBeforeOverlayDraw (FUN_0045a9f0)
#include "Interface/win_factory.h"
#include "Resources/StringIDs.h"

// Retail DAT_0066dbc8 -- WINFACTORY<NN_NetworkOperation> static (LAB_00472120 -> FUN_00474600;
// Create FUN_00474670; atexit LAB_00472140 -> FUN_00579380).
CWinfactory<CNNNetworkOperation> g_NNNetworkOperationFactory("NN_NetworkOperation");

namespace
{
    char const g_ExitFrameMesh[] = "Interface\\NeuroNet\\Options\\alt-f4window.cmp"; // 005d04a8
}

CNNNetworkOperation::CNNNetworkOperation()
    : m_ResultFn(nullptr)
    , m_ResultArg(nullptr)
{
    // Inlined into FUN_00474670 (0x004746a9). DAT_0067dccc is the modal capture count.
    PushClientTimingPause();
    g_ModalCaptureCount = g_ModalCaptureCount + 1;
}

CNNNetworkOperation::~CNNNetworkOperation()
{
    // FUN_004721a0.
    g_ModalCaptureCount = g_ModalCaptureCount - 1;
    Win3DSetKeyFocus(nullptr);
    HUDPopInputFocus(AsHUDCmdHandler());
    PopClientTimingPause();
}

bool CNNNetworkOperation::Create(CWin3D* newParent, void* data)
{
    // FUN_00472230 (RET 8).
    MouseSetCursor("Arrow", false);

    Vector const zero = {0.0f, 0.0f, 0.0f};

    Vector framePosition = {0.0f, 0.0f, -1.0f};
    CreateStaticControl("ExitFrame", g_ExitFrameMesh, &framePosition, nullptr, &zero, 0, 0, 0, 1, 1,
                        0, 1, 0, 0, 0, &zero);

    Vector textPosition = {0.0f, NNFloatBits(0x3d71a9fc), -1.0f};
    m_ExitText = CreateTextControl("ExitText", "Normal", &textPosition, nullptr,
                                 NNFloatBits(0x3eb851ec), NNFloatBits(0x3cf5c28f),
                                 NNFloatBits(0x3fa00000), IDS_MP_PLEASE_WAIT, 1, 0, 0);

    // The text's Font::String (+0x334) goes multi-line (re-laid out via +0x28 = 0). No null test
    // on the text.
    FontString* const font = m_ExitText->GetFontString();
    if (font->m_MultiLine != 1)
    {
        font->m_MultiLine = 1;
        font->m_LayoutGen = 0;
    }

    m_DrawLayer = 0x6e;
    m_DrawSubLayer = 6;
    m_CursorDrawFlag = NNModalPauseGame();
    Win3DSetKeyFocus(this);
    HUDPushInputFocus(AsHUDCmdHandler());
    RegisterEvent(USER_CANCEL);
    RegisterEvent(USER_ENTER);

    return CWin3D::Create(newParent, data); // FUN_004b5060
}

void CNNNetworkOperation::Close()
{
    NNModalResumeGame(m_CursorDrawFlag);
    if (m_ResultFn != nullptr)
        m_ResultFn(m_ResultArg, 0);
    ReleaseMouse();
    CWin3D::DeleteTree(this); // FUN_0043d2a0, inlined in retail
}

void CNNNetworkOperation::Draw()
{
    // FUN_00488960.
    Win3DFlushBeforeOverlayDraw(); // FUN_0045a9f0
    CWinControl::Draw();            // tail call FUN_005a0760
}

bool CNNNetworkOperation::KeyEvent(unsigned key, unsigned char* modifiers)
{
    // LAB_00472450 (RET 8): Escape with modifier bit 1 clear cancels the wait.
    if ((*modifiers & WIN3D_KEY_PRESSED) != 0)
        return false;
    if (key != VK_ESCAPE)
        return false;
    Close();
    return true;
}

intptr_t CNNNetworkOperation::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_00472390 (RET 0xc): 0x42 recentres; every message returns 0 without reaching
    // WinControl's switch.
    (void)b;
    if (msg == WIN_PROP_PLACE_AT_OFFSET)
    {
        float const* const offset3 = reinterpret_cast<float const*>(a);
        SetOffset(offset3[0], offset3[1], offset3[2]);
        SetPosition(&m_Position);
    }
    return 0;
}

bool CNNNetworkOperation::OnEvent(unsigned msgID)
{
    // LAB_004723d0: 0xf closes the dialog; 0x11 is swallowed.
    if (msgID == USER_CANCEL)
    {
        Close();
        return true;
    }
    if (msgID == USER_ENTER)
        return true;
    return false;
}

void NNNetworkOperationOpen(unsigned ids)
{
    // FUN_00473ad0.
    if (Win3DFindByClassName("NN_NetworkOperation") != nullptr)
        return;
    CWin3D* const created =
        WinFactoryCreate("NN_NetworkOperation", "NN_NetworkOperation", nullptr, nullptr);
    if (created == nullptr)
        return;
    CNNNetworkOperation* const dialog = static_cast<CNNNetworkOperation*>(created);
    Vector const zero = {0.0f, 0.0f, 0.0f};
    dialog->SetProperty(WIN_PROP_PLACE_AT_OFFSET, reinterpret_cast<uintptr_t>(&zero), 0);
    if (dialog->m_ExitText != nullptr)
        dialog->m_ExitText->SetProperty(TEXT_PROP_SET_IDS, ids, 0);
    dialog->CaptureMouse();
}

void NNNetworkOperationClose()
{
    // FUN_00473b60.
    CWin3D* const found = Win3DFindByClassName("NN_NetworkOperation");
    if (found == nullptr)
        return;
    static_cast<CNNNetworkOperation*>(found)->Close();
}

bool NNNetworkOperationIsOpen()
{
    // FUN_00473be0.
    return Win3DFindByClassName("NN_NetworkOperation") != nullptr;
}
