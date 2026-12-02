// The error box: building it and running its blocking message loop until OK. See nn_error.h.
//
// Retail: freelancer.exe, class NN_Error.

#include "NeuroNet/Dialogs/nn_error.h"

#include "Core/client_frame_tick.h"  // BeginClientRenderFrame / EndClientRenderFrame
#include "common_misc.h"        // WaitForClientRunPermission / GiveServerRunPermission
#include "server_pub.h"      // IServer
#include "Common/Fonts/font_string.h"        // FontString (+0x28 m_LayoutGen, +0x30 m_MultiLine)
#include "Core/globals.h"            // PumpMessages, GetClientFrameTimeCapped, timing pause
#include "Interface/event_handler.h"
#include "Common/mouse.h"      // MouseFrameUpdate (FUN_0041f150)
#include "Network/login_mgr.h"          // g_Server (DAT_0067ecd0)
#include "NeuroNet/nn_modal.h"
#include "NeuroNet/Controls/nn_text_control.h"    // CNNTextControl::GetFontString (+0x334)
#include "Interface/win3d.h"
#include "Interface/win3d_renderables.h"  // Win3DFlushBeforeOverlayDraw (FUN_0045a9f0)
#include "Interface/win_factory.h"
#include "Interface/wire_controls.h"
#include "string_ids.h"

#include <stdlib.h>
#include <windows.h>

// Retail DAT_0066db70 -- WINFACTORY<NN_Error> static (LAB_004724d0 -> FUN_00474880; Create
// FUN_004748f0; atexit LAB_004724f0 -> FUN_00579380).
CWinfactory<CNNError> g_NNErrorFactory("NN_Error");

namespace
{
    // DAT_0066dc04 -- zeroed by every NN_Error dismiss path and read by FUN_00473e00. Nothing
    // writes anything else to it, so FUN_00473e00's result is always true.
    int g_NNErrorPending = 0;

    char const g_ErrorFrameMesh[] = "Interface\\NeuroNet\\errorexplanation.cmp"; // 005d076c
}

CNNError::CNNError()
{
    // Inlined in FUN_004748f0.
    PushClientTimingPause();
    g_ModalCaptureCount = g_ModalCaptureCount + 1;
}

CNNError::~CNNError()
{
    // FUN_00472520.
    g_ModalCaptureCount = g_ModalCaptureCount - 1;
    Win3DSetKeyFocus(nullptr);
    HUDPopInputFocus(AsHUDCmdHandler());
    PopClientTimingPause();
}

bool CNNError::Create(CWin3D* newParent, void* data)
{
    // FUN_004725b0.
    MouseSetCursor("Arrow", false); // FUN_0041dde0

    Vector const zero = {0.0f, 0.0f, 0.0f};

    Vector framePosition = {0.0f, 0.0f, NNFloatBits(0xbfd9999a)};
    CreateStaticControl("Frame", g_ErrorFrameMesh, &framePosition, nullptr, &zero, 0, 0, 0, 1, 1, 0,
                        1, 0, 0, 0, &zero);

    Vector textPosition = {0.0f, 0.0f, -1.0f};
    m_Text = CreateTextControl("Text", "SubHeader", &textPosition, nullptr, NNFloatBits(0x3f07ae14),
                             NNFloatBits(0x3e08b439), NNFloatBits(0x3fa00000), 0, 1, 0, 0);
    // Text's Font::String goes multi-line (re-laid out) unless it already is. No null test.
    FontString* const textFont = m_Text->GetFontString();
    if (textFont->m_MultiLine != 1)
    {
        textFont->m_MultiLine = 1;
        textFont->m_LayoutGen = 0;
    }

    Vector buttonPosition = {NNFloatBits(0xbc449ba6), NNFloatBits(0xbd99999a), -1.0f};
    Vector buttonExtents = {NNFloatBits(0x3e083127), NNFloatBits(0x3cd4fdf4), 0.0f};
    m_OkayButton = CreateWireButtonControl("ErrorOkayButton", "ui_select_item", &buttonPosition,
                                         &buttonExtents, 0, 0, 0, 0, 0);

    Vector okayPosition = {NNFloatBits(0xbcbc6a7f), NNFloatBits(0xbdb851ec), -1.0f};
    m_OkayText = CreateTextControl("ErrorOkayText", "ButtonText", &okayPosition, nullptr,
                                 NNFloatBits(0x3e21cac1), NNFloatBits(0x3d75c28f),
                                 NNFloatBits(0x3fa00000), IDS_OK, 1, 0, 0);

    Vector titlePosition = {NNFloatBits(0xbe6c8b44), NNFloatBits(0x3def9db2), -1.0f};
    m_Title = CreateTextControl("ErrorDialogTitle", "PageHeader", &titlePosition, nullptr,
                              NNFloatBits(0x3ee66666), NNFloatBits(0x3d75c28f),
                              NNFloatBits(0x3f99999a), IDS_NEURAL_NET_PROPERTIES, 1, 0, 1);
    // The same Font::String poke on the title.
    FontString* const titleFont = m_Title->GetFontString();
    if (titleFont->m_MultiLine != 1)
    {
        titleFont->m_MultiLine = 1;
        titleFont->m_LayoutGen = 0;
    }

    // No null test on the title.
    m_Title->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(L"Freelancer Encountered an Error"), 0);

    m_DrawLayer = 0x6e;
    m_DrawSubLayer = 6;
    m_CursorDrawFlag = NNModalPauseGame();
    Win3DSetKeyFocus(this);
    HUDPushInputFocus(AsHUDCmdHandler());
    RegisterEvent(USER_CANCEL);
    RegisterEvent(USER_ENTER);

    return CWin3D::Create(newParent, data); // FUN_004b5060
}

void CNNError::Dismiss()
{
    g_NNErrorPending = 0;
    if (parent != nullptr)
        parent->ProcessMessage(WIN_MSG_CONFIRM_ANSWER, 0, 0);
    NNModalResumeGame(m_CursorDrawFlag);
    ReleaseMouse();
    CWin3D* child = childHead;
    while (child != nullptr)
    {
        CWin3D* const next = child->nextSibling;
        Win3DDeleteTree(child);
        child = next;
    }
    Destroy();
    delete this;
}

void CNNError::Draw()
{
    // FUN_00488960.
    Win3DFlushBeforeOverlayDraw(); // FUN_0045a9f0
    CWinControl::Draw();            // FUN_005a0760
}

bool CNNError::KeyEvent(unsigned key, unsigned char* modifiers)
{
    // LAB_00472940: only with modifier bit 1 set, Escape or Enter dismisses.
    if ((*modifiers & WIN3D_KEY_PRESSED) == 0)
        return false;
    if (key != VK_ESCAPE && key != VK_RETURN)
        return false;
    Dismiss();
    return true;
}

intptr_t CNNError::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_00472880: every message returns 0 without reaching WinControl's switch.
    (void)b;
    if (msg == WIN_NOTIFY_CLICK)
    {
        if (a == reinterpret_cast<uintptr_t>(m_OkayButton))
            Dismiss();
        return 0;
    }
    if (msg == WIN_PROP_PLACE_AT_OFFSET)
    {
        float const* const offset3 = reinterpret_cast<float const*>(a);
        SetOffset(offset3[0], offset3[1], offset3[2]);
        SetPosition(&m_Position);
    }
    return 0;
}

bool CNNError::OnEvent(unsigned msgID)
{
    // LAB_004727f0: 0xf or 0x11 dismisses; anything else is not handled.
    if (msgID != USER_CANCEL && msgID != USER_ENTER)
        return false;
    Dismiss();
    return true;
}

namespace
{
    // The head FUN_00473c00 and FUN_00473cb0 share.
    void RaiseWithIDs(unsigned ids, CWin3D* parent)
    {
        if (Win3DFindByClassName("NN_Error") != nullptr)
            return;
        CWin3D* const created = WinFactoryCreate("NN_Error", "NN_Error", parent, nullptr);
        if (created == nullptr)
            return;
        CNNError* const dialog = static_cast<CNNError*>(created);
        Vector const zero = {0.0f, 0.0f, 0.0f};
        dialog->SetProperty(WIN_PROP_PLACE_AT_OFFSET, reinterpret_cast<uintptr_t>(&zero), 0);
        if (dialog->m_Title != nullptr)
            dialog->m_Title->m_Flags = (unsigned char)(dialog->m_Title->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
        if (dialog->m_Text != nullptr)
            dialog->m_Text->SetProperty(TEXT_PROP_SET_IDS, ids, 0);
        dialog->CaptureMouse();
    }
}

void NNErrorOpen(unsigned ids, CWin3D* parent)
{
    // FUN_00473c00.
    RaiseWithIDs(ids, parent);
}

CWin3D* NNErrorFind()
{
    // FUN_00473ca0.
    return Win3DFindByClassName("NN_Error");
}

void NNErrorRunModal(unsigned ids, bool updateServer, CWin3D* parent)
{
    // FUN_00473cb0.
    RaiseWithIDs(ids, parent);

    int exitCode = 0;
    if (Win3DFindByClassName("NN_Error") == nullptr)
        return;
    do
    {
        Sleep(10);
        if (!PumpMessages(&exitCode))
            return;
        if (updateServer)
        {
            if (g_Server != nullptr)
                g_Server->Update(); // +0x2c
        }
        else
        {
            WaitForClientRunPermission();
        }
        Win3DUpdateAll(GetClientFrameTimeCapped()); // FUN_0059e080(FUN_0042d680())
        if (BeginClientRenderFrame())               // FUN_00424f30
        {
            Win3DDrawAll();         // FUN_0059e300
            EndClientRenderFrame(); // FUN_00425080 + FUN_00425140
        }
        if (!updateServer)
            GiveServerRunPermission();
    } while (Win3DFindByClassName("NN_Error") != nullptr);
}

bool NNErrorRunModalMessage(char const* message)
{
    // FUN_00473e00.
    if (Win3DFindByClassName("NN_Error") != nullptr)
        return true;

    // Retail repeats the lookup.
    if (Win3DFindByClassName("NN_Error") == nullptr)
    {
        CWin3D* const created = WinFactoryCreate("NN_Error", "NN_Error", nullptr, nullptr);
        if (created != nullptr)
        {
            CNNError* const dialog = static_cast<CNNError*>(created);
            Vector const zero = {0.0f, 0.0f, 0.0f};
            dialog->SetProperty(WIN_PROP_PLACE_AT_OFFSET, reinterpret_cast<uintptr_t>(&zero), 0);
            if (dialog->m_Title != nullptr)
                dialog->m_Title->m_Flags = (unsigned char)(dialog->m_Title->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
            wchar_t wide[0x400];
            mbstowcs(wide, message, 0x400);
            if (dialog->m_Text != nullptr)
                dialog->m_Text->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(wide), 0);
            dialog->CaptureMouse();
        }
    }

    int exitCode = 0;
    Sleep(10);
    if (!PumpMessages(&exitCode))
        return g_NNErrorPending == 0;

    do
    {
        Win3DUpdateAll(GetClientFrameTimeCapped());
        CWin3D* const live = Win3DFindByClassName("NN_Error");
        if (live == nullptr)
            break;
        if (BeginClientRenderFrame())
        {
            Win3DBeginDraw();              // FUN_0059e500
            live->Draw();                  // slot 13
            Win3DFlushBeforeOverlayDraw(); // FUN_0045a9f0
            MouseFrameUpdate();            // FUN_0041f150
            EndClientRenderFrame();        // FUN_00425080 + FUN_00425140
        }
        Sleep(10);
    } while (PumpMessages(&exitCode));

    return g_NNErrorPending == 0;
}
