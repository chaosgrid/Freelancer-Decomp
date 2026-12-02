// The quit confirmation box: building it and handling its Yes / No answer. See nn_exit.h.
//
// Retail: freelancer.exe, class NN_Exit.

#include "NeuroNet/Dialogs/nn_exit.h"

#include "Core/globals.h"            // g_Client.window (DAT_0067eca0)
#include "Interface/event_handler.h"
#include "Common/mouse.h"      // MouseSetCursor, Get/SetClientMouseCursorDrawFlag
#include "GameFlow/nav_bar.h"            // NavBarCloseService (FUN_004424f0)
#include "NeuroNet/nn_pause.h"           // CNNPause::CloseNow (FUN_004a7560)
#include "NeuroNet/nn_main_button.h"     // g_NNKeepPanelOpen (DAT_0066d359)
#include "NeuroNet/nn_modal.h"
#include "NeuroNet/Missions/nn_story_star.h"      // StoryStarOnMissionMessage (FUN_004b9c60)
#include "NeuroNet/Controls/nn_text_control.h"
#include "Interface/win3d.h"
#include "Interface/win3d_renderables.h"  // Win3DFlushBeforeOverlayDraw (FUN_0045a9f0)
#include "Interface/win_factory.h"
#include "Interface/wire_controls.h"

#include "common_text.h"        // FmtStr

#include <stdio.h>
#include <windows.h>

// Retail DAT_0066db08 -- WINFACTORY<NN_Exit> static (LAB_00471740 -> FUN_00471fb0; Create
// FUN_00472020; atexit LAB_00471760 -> FUN_00579380).
CWinfactory<CNNExit> g_NNExitFactory("NN_Exit");

namespace
{
    char const g_ExitFrameMesh[] = "Interface\\NeuroNet\\Options\\alt-f4window.cmp";     // 005d04a8
    char const g_ExitTextFrameMesh[] = "Interface\\NeuroNet\\Options\\alt-f4textplain.3db"; // 005d046c
}

CNNExit::CNNExit()
    : m_ResultFn(nullptr)
    , m_ResultArg(nullptr)
    , m_Immediate(0)
{
    // Inlined in FUN_00472020. Nothing else is written before Create.
}

CNNExit::~CNNExit()
{
    // FUN_00471790.
    HUDPopInputFocus(AsHUDCmdHandler());
}

bool CNNExit::Create(CWin3D* newParent, void* data)
{
    // FUN_00471810.
    //
    // Close NN_MainButton's panel unless something holds it open (DAT_0066d359).
    if (g_NNKeepPanelOpen == 0)
        NNMainButtonOnModalOpen();
    NavBarCloseService(true); // FUN_004424f0(1)

    CNNPause* const pause = static_cast<CNNPause*>(Win3DFindByName("NN_Pause"));
    if (pause != nullptr)
        pause->CloseNow();   // FUN_004a7560

    // Lower-case in retail; the lookup is stricmp.
    MouseSetCursor("arrow", false);

    Vector const zero = {0.0f, 0.0f, 0.0f};

    Vector framePosition = {0.0f, 0.0f, -1.0f};
    CreateStaticControl("ExitFrame", g_ExitFrameMesh, &framePosition, nullptr, &zero, 0, 0, 0, 1, 1,
                        0, 1, 0, 0, 0, &zero);

    Vector textFramePosition = {0.0f, NNFloatBits(0x3cf5c288), -1.0f};
    CreateStaticControl("ExitTextFrame", g_ExitTextFrameMesh, &textFramePosition, nullptr, &zero, 0,
                        0, 1, 0, 1, 0, 1, 0, 0, 0, &zero);

    Vector textPosition = {0.0f, NNFloatBits(0x3d0b4394), -1.0f};
    m_ExitText = CreateTextControl("ExitText", "PageHeader", &textPosition, nullptr,
                                 NNFloatBits(0x3eb851ec), NNFloatBits(0x3cf5c28f),
                                 NNFloatBits(0x3fc00000), 0, 1, 0, 0);

    // Two buttons side by side. The row coordinate i * step - origin is rounded to float; the
    // box and the caption add their offsets to it as the X component.
    float const ROW_STEP = NNFloatBits(0x3e4ccccd);     // DAT_005d043c 0.2
    float const ROW_ORIGIN = NNFloatBits(0x3e6b851e);   // DAT_005d0438 0.23
    float const BOX_OFFSET = NNFloatBits(0x3e051eb8);   // DAT_005d0434 0.13
    float const CAPTION_OFFSET = NNFloatBits(0x3e051eb9); // DAT_005d041c
    for (int index = 0; index < 2; ++index)
    {
        float const row = (float)index * ROW_STEP - ROW_ORIGIN;
        char name[0x100];

        sprintf(name, "ExitButtonBox%d", index);
        Vector boxPosition = {row + BOX_OFFSET, NNFloatBits(0xbd99999a), -1.0f};
        Vector boxExtents = {NNFloatBits(0x3db645a2), NNFloatBits(0x3cac0831), 0.0f};
        m_ButtonBox[index] = CreateWireButtonControl(name, "ui_select_item", &boxPosition,
                                                   &boxExtents, 0, 0, 0, 0, 0);

        sprintf(name, "ExitButtonText%d", index);
        Vector captionPosition = {row + CAPTION_OFFSET, NNFloatBits(0xbd916873), -1.0f};
        m_ButtonText[index] = CreateTextControl(name, "ButtonText", &captionPosition, nullptr,
                                              NNFloatBits(0x3e8a3d71), NNFloatBits(0x3cf5c28f),
                                              NNFloatBits(0x3fc00000), 0, 1, 0, 0);
    }

    // No null test on the three captions.
    m_ExitText->SetProperty(TEXT_PROP_SET_IDS, 0x726, 0);
    m_ButtonText[0]->SetProperty(TEXT_PROP_SET_IDS, 0x727, 0);
    m_ButtonText[1]->SetProperty(TEXT_PROP_SET_IDS, 0x728, 0);

    m_DrawLayer = 0x6e;
    m_DrawSubLayer = 6;
    m_CursorDrawFlag = NNModalPauseGame();
    HUDPushInputFocus(AsHUDCmdHandler());
    RegisterEvent(USER_YES);
    RegisterEvent(USER_NO);
    RegisterEvent(USER_CANCEL);
    RegisterEvent(USER_ENTER);

    return CWin3D::Create(newParent, data); // FUN_004b5060
}

void CNNExit::Close(int result)
{
    NNModalResumeGame(m_CursorDrawFlag);
    if (m_ResultFn != nullptr)
        m_ResultFn(m_ResultArg, result);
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

void CNNExit::Update()
{
    // FUN_00471e00 -- no WinControl Update call. With +0x338 set the dialog confirms at once:
    // the same sequence as the confirm button, DestroyWindow included.
    if (m_Immediate == 0)
        return;
    Close(0);
    DestroyWindow(g_Client.window);
}

void CNNExit::Draw()
{
    // FUN_00471b60.
    if (GetClientMouseCursorDrawFlag() == 0)
        SetClientMouseCursorDrawFlag(1);
    Win3DFlushBeforeOverlayDraw(); // FUN_0045a9f0
    CWinControl::Draw();            // FUN_005a0760
}

intptr_t CNNExit::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_00471cb0. Nothing reaches WinControl's switch: every path returns 0 here.
    (void)b;
    if (msg == WIN_NOTIFY_CLICK)
    {
        int index = 0;
        while (index < 2)
        {
            if (a == reinterpret_cast<uintptr_t>(m_ButtonBox[index]))
                break;
            index = index + 1;
        }
        if (index == 2)
            return 0;
        // Box 0 confirms and closes the game window, box 1 cancels.
        if (index == 0)
        {
            Close(0);
            DestroyWindow(g_Client.window);
            return 0;
        }
        Close(1);
        return 0;
    }
    if (msg != WIN_PROP_PLACE_AT_OFFSET)
        return 0;

    float const* const offset3 = reinterpret_cast<float const*>(a);
    SetOffset(offset3[0], offset3[1], offset3[2]);
    SetPosition(&m_Position);
    return 0;
}

bool CNNExit::OnEvent(unsigned msgID)
{
    // LAB_00471b90.
    switch (msgID)
    {
    case USER_CANCEL:
    case USER_NO:
        Close(1);
        return true;
    case USER_ENTER:
    case USER_YES:
        Close(0);
        DestroyWindow(g_Client.window);
        return true;
    default:
        return false;
    }
}

void NNExitPostShipLostMessage()
{
    // FUN_00471e80.
    FmtStr text;
    text.BeginMadLib(0x723);
    text.EndMadLib();
    StoryStarOnMissionMessage(&text, 5);
}

void NNExitOpen(bool immediate)
{
    // FUN_00471f30.
    if (Win3DFindByClassName("NN_Exit") != nullptr)
        return;
    CWin3D* const created = WinFactoryCreate("NN_Exit", "NN_Exit", nullptr, nullptr);
    if (created == nullptr)
        return;
    CNNExit* const exit = static_cast<CNNExit*>(created);
    Vector const zero = {0.0f, 0.0f, 0.0f};
    exit->SetProperty(WIN_PROP_PLACE_AT_OFFSET, reinterpret_cast<uintptr_t>(&zero), 0);
    exit->m_Immediate = immediate ? 1 : 0;
    exit->CaptureMouse();
}
