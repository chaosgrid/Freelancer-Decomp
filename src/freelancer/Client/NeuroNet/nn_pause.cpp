// The pause window: building its buttons, the per-frame update, key handling and DoAction. See
// nn_pause.h.
//
// Retail: freelancer.exe, Client\nn\NN_Pause.cpp, class NN_Pause.

#include "NeuroNet/nn_pause.h"

#include "Core/globals.h"               // IsClientServerTickPaused (FUN_0042d730), SetClientServerTickPause
#include "GameFlow/Thorn/gf_script.h"      // g_GFScriptManager (DAT_0066d2d0), CanSkipAll (FUN_004568a0)
#include "Interface/event_handler.h"  // HUDPushInputFocus / HUDPopInputFocus / HUDPostCommand
#include "Space/HUD/hud_target.h"
#include "Common/Fonts/ids_strings.h"           // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Common/mouse.h"         // MouseSetCursor, Get/SetClientMouseCursorDrawFlag
#include "Interface/wire_controls.h"          // WireButtonControl::m_WireState2 (+0x35d)
#include "Interface/Pages/intro_focus.h"      // MenuNavSetIntroModeRequest (FUN_00564b10, DAT_0067c200)
#include "NeuroNet/nn_load_save.h"           // OpenNNLoadSave (FUN_00488970)
#include "GameFlow/location_controller.h"    // GetClientLocationCurrentBase (DAT_0066873c)
#include "GameFlow/nav_bar.h"               // NavBarCloseService (FUN_004424f0)
#include "NeuroNet/Dialogs/nn_confirm.h"            // NNConfirmOpen (FUN_004889e0)
#include "NeuroNet/Economy/nn_inventory.h"          // IsPlayerDockedRetail (FUN_004c4810)
#include "NeuroNet/nn_modal.h"              // g_NNScreenUp, NNMainButtonOnModalOpen, NNFloatBits
#include "NeuroNet/Controls/nn_rollover.h"           // NNRolloverHideGlobal (FUN_004b65a0)
#include "NeuroNet/Controls/nn_text_control.h"
#include "Space/player_behavior.h"       // GetPlayerObjRW (FUN_0054baf0)
#include "Interface/win3d.h"
#include "Interface/win3d_renderables.h"     // Win3DFlushBeforeOverlayDraw (FUN_0045a9f0)
#include "Interface/win_factory.h"

#include "common_misc.h"           // SinglePlayer
#include "dacom.h"                 // FDUMP
#include "string_ids.h"

#include <stdio.h>
#include <windows.h>

// Retail DAT_00672144 -- WINFACTORY<NN_Pause> static (LAB_004a6ad0 -> FUN_004a76b0; Create
// FUN_004a7720; atexit LAB_004a6af0 -> FUN_00579380).
CWinfactory<CNNPause> g_NNPauseFactory("NN_Pause");

namespace
{
    char const g_PauseBlackPlaneMesh[] = "Interface\\NeuroNet\\MISC_bigblackplane.3db"; // 005d21b0
    char const g_PauseFrameMesh[] = "Interface\\NeuroNet\\Options\\escapewindow2.cmp";  // 005d4720
}

CNNPause::CNNPause()
    : m_CursorDrawFlag(0)
    , m_ClosePending(0)
    , m_Title(nullptr)
{
    // Inlined into FUN_004a7720 (0x004a7759). Retail leaves the other members to Create, which
    // writes them before anything reads them; the port zeroes them here.
    Pad332[0] = 0;
    Pad332[1] = 0;
    for (int index = 0; index < 5; ++index)
    {
        m_ButtonBox[index] = nullptr;
        m_ButtonText[index] = nullptr;
        m_ButtonAction[index] = 0;
    }
}

CNNPause::~CNNPause()
{
    // FUN_004a6b20.
    HUDPopInputFocus(AsHUDCmdHandler());
}

bool CNNPause::Create(CWin3D* newParent, void* data)
{
    // FUN_004a6ba0 (RET 8).
    // No DAT_0066d359 test before closing NN_MainButton's panel here, unlike NN_Exit.
    NNMainButtonOnModalOpen();
    NavBarCloseService(true); // FUN_004424f0(1)
    NNRolloverHideGlobal();
    MouseSetCursor("arrow", false);

    Vector const zero = {0.0f, 0.0f, 0.0f};

    // Flags: NoZEnable 0, ZClear 0, NoMeshRender 0, NoWireRender 1, NoColoring 1,
    // RenderToWindow 0, NoClearRender 1.
    Vector const planePosition = {0.0f, 0.0f, -1.0f};
    CreateStaticControl("Pause_BlackPlane", g_PauseBlackPlaneMesh, &planePosition, nullptr, &zero, 0,
                        0, 0, 1, 1, 0, 1, 0, 0, 0, &zero);

    // {0, 0.009, -1}
    Vector const framePosition = {0.0f, NNFloatBits(0x3c1374c0), -1.0f};
    CreateStaticControl("PauseFrame", g_PauseFrameMesh, &framePosition, nullptr, &zero, 0, 0, 0, 1, 1,
                        0, 1, 0, 0, 0, &zero);

    // {-1.49e-8 (0xb2800000), 0.22, -1}, 0.35 x 0.03, 2.7.
    Vector const titlePosition = {NNFloatBits(0xb2800000), NNFloatBits(0x3e6147af), -1.0f};
    m_Title = CreateTextControl("PauseTitle", "PageHeader", &titlePosition, nullptr,
                              NNFloatBits(0x3eb33333), NNFloatBits(0x3cf5c28f),
                              NNFloatBits(0x402ccccd), 0, 1, 0, 0);

    // The button actions; the first is always 1 (resume). FUN_004568a0 (CanSkipAll) is asked
    // before the docked byte is tested (0x004a6ce2).
    int count = 0;
    if (SinglePlayer())
    {
        bool const docked = GetClientLocationCurrentBase() != 0;
        bool const canSkip = g_GFScriptManager.CanSkipAll();
        if (canSkip && docked)
        {
            m_ButtonAction[1] = PAUSE_ACTION_SAVE;
            m_ButtonAction[2] = PAUSE_ACTION_LOAD;
            m_ButtonAction[3] = PAUSE_ACTION_OPTIONS;
            m_ButtonAction[4] = PAUSE_ACTION_MAIN_MENU;
            count = 5;
        }
        else
        {
            m_ButtonAction[1] = PAUSE_ACTION_LOAD;
            m_ButtonAction[2] = PAUSE_ACTION_OPTIONS;
            m_ButtonAction[3] = PAUSE_ACTION_MAIN_MENU;
            count = 4;
        }
    }
    else
    {
        m_ButtonAction[1] = PAUSE_ACTION_EXIT_GAME;
        m_ButtonAction[2] = 7;
        m_ButtonAction[3] = PAUSE_ACTION_OPTIONS;
        m_ButtonAction[4] = PAUSE_ACTION_MAIN_MENU;
        count = 5;
    }
    m_ButtonAction[0] = PAUSE_ACTION_RESUME;

    // Row origin / step: 0.149 / 0.0825, or 0.128375 / 0.09625 for four rows.
    float rowOrigin = NNFloatBits(0x3e189375);
    float rowStep = NNFloatBits(0x3da8f5c3);
    if (count == 4)
    {
        rowOrigin = NNFloatBits(0x3e0374bd);
        rowStep = NNFloatBits(0x3dc51eb9);
    }

    // Y = origin - i * step, kept in the x87 registers and stored once as float.
    for (int index = 0; index < count; ++index)
    {
        float const rowY = (float)((double)rowOrigin -
                                              (double)index *
                                                  (double)rowStep);
        char name[0x100];

        // Half extents {0.175, 0.028, 0}.
        sprintf(name, "PauseButtonBox%d", index);
        Vector const boxPosition = {0.0f, rowY, -1.0f};
        Vector const boxExtents = {NNFloatBits(0x3e333333), NNFloatBits(0x3ce56042), 0.0f};
        m_ButtonBox[index] = CreateWireButtonControl(name, nullptr, &boxPosition, &boxExtents, 0, 0, 0,
                                                   0, 0);
        // The last box flushes the line batchers after its Draw (+0x35d |= 1, no null test).
        if (index == count - 1)
        {
            CWireButtonControl* const wire = m_ButtonBox[index];
            wire->m_WireState2 = (unsigned char)(wire->m_WireState2 | WIRE2_FLUSH_BATCHERS);
        }

        // The 0.005 is DAT_005d3e44.
        sprintf(name, "PauseButtonText%d", index);
        float const textY = (float)((double)rowY +
                                               (double)NNFloatBits(0x3ba3d70a));
        Vector const textPosition = {NNFloatBits(0x32300000), textY, -1.0f};
        m_ButtonText[index] = CreateTextControl(name, "ButtonText", &textPosition, nullptr,
                                              NNFloatBits(0x3e8a3d71), NNFloatBits(0x3cf5c28f),
                                              NNFloatBits(0x3fc00000), 0, 1, 0, 0);
    }

    for (int index = count; index < 5; ++index)
    {
        m_ButtonBox[index] = nullptr;
        m_ButtonText[index] = nullptr;
        m_ButtonAction[index] = 0;
    }

    // No null test on the title.
    if (SinglePlayer())
        m_Title->SetProperty(TEXT_PROP_SET_IDS, 0x71c, 0);
    else
        m_Title->SetProperty(TEXT_PROP_SET_IDS, 0x724, 0);

    // Each row's caption and tooltip by its action.
    for (int index = 0; index < count; ++index)
    {
        unsigned captionIDs = 0;
        unsigned toolTipIDs = 0;
        switch (m_ButtonAction[index])
        {
        case PAUSE_ACTION_RESUME: captionIDs = 0x71d; toolTipIDs = 0x33a; break;
        case PAUSE_ACTION_SAVE: captionIDs = 0x71e; toolTipIDs = 0x33b; break;
        case PAUSE_ACTION_LOAD: captionIDs = 0x71f; toolTipIDs = 0x33c; break;
        case PAUSE_ACTION_OPTIONS: captionIDs = 0x720; toolTipIDs = 0x33d; break;
        case PAUSE_ACTION_MAIN_MENU: captionIDs = 0x721; toolTipIDs = 0x33e; break;
        case PAUSE_ACTION_EXIT_GAME: captionIDs = 0x752; toolTipIDs = 0x33f; break;
        case 7: captionIDs = 0x725; toolTipIDs = 0x340; break;
        default: continue;
        }
        m_ButtonText[index]->SetProperty(TEXT_PROP_SET_IDS, captionIDs, 0);
        m_ButtonBox[index]->SetProperty(WIN_PROP_TOOL_TIP, toolTipIDs, 0);
    }

    m_DrawLayer = 0x64;
    m_DrawSubLayer = 6;
    // FUN_004a7670's body, inlined in retail.
    m_CursorDrawFlag = NNModalPauseGame();
    HUDPushInputFocus(AsHUDCmdHandler()); // FUN_00577b40
    RegisterEvent(USER_ENTER);
    RegisterEvent(USER_CANCEL);
    RegisterEvent(USER_PAUSE);

    return CWin3D::Create(newParent, data); // FUN_004b5060
}

void CNNPause::Update()
{
    // LAB_004a70d0: the software cursor is forced on, then a pending close deletes the window.
    CWinControl::Update();
    if (GetClientMouseCursorDrawFlag() == 0)
        SetClientMouseCursorDrawFlag(1);
    if (m_ClosePending == 0)
        return;
    Win3DDeleteTree(this); // FUN_0043d2a0, inlined in retail
}

void CNNPause::Draw()
{
    // FUN_00488960.
    Win3DFlushBeforeOverlayDraw(); // FUN_0045a9f0
    CWinControl::Draw();            // tail call FUN_005a0760
}

bool CNNPause::ProcessMessage(unsigned msg, unsigned a, unsigned b)
{
    // LAB_004a70a0 (RET 0xc): NN_Confirm's answer (0x3006) goes on to slot 42.
    if (msg == WIN_MSG_CONFIRM_ANSWER)
        SetProperty(WIN_MSG_CONFIRM_ANSWER, a, b);
    return false;
}

intptr_t CNNPause::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_004a7130 (RET 0xc). Nothing reaches WinControl's switch: every path returns 0 here.
    (void)b;
    if (msg == WIN_NOTIFY_CLICK)
    {
        int index = 0;
        while (index < 5)
        {
            if (a == reinterpret_cast<uintptr_t>(m_ButtonBox[index]))
                break;
            index = index + 1;
        }
        if (index == 5)
            return 0;
        // Retail's -1 test (0x004a71f4) cannot hold here.
        DoAction(m_ButtonAction[index]);
        return 0;
    }
    if (msg == WIN_PROP_PLACE_AT_OFFSET)
    {
        float const* const offset3 = reinterpret_cast<float const*>(a);
        SetOffset(offset3[0], offset3[1], offset3[2]);
        SetPosition(&m_Position);
        return 0;
    }
    if (msg != WIN_MSG_CONFIRM_ANSWER || a != 1)
        return 0;

    // NN_Confirm said yes: USER_EXIT_GAME (0xc5); the window goes at the next Update.
    HUDPostCommand(USER_EXIT_GAME, 0);
    NNModalResumeGame(m_CursorDrawFlag);
    ReleaseMouse();
    m_ClosePending = 1;
    return 0;
}

bool CNNPause::OnEvent(unsigned msgID)
{
    // LAB_004a7070 (RET 4).
    if (msgID == USER_CANCEL || msgID == USER_ENTER || msgID == USER_PAUSE)
    {
        DoAction(1);
        return true;
    }
    return false;
}

void CNNPause::ResumeAndDelete()
{
    NNModalResumeGame(m_CursorDrawFlag);
    ReleaseMouse();
    Win3DDeleteTree(this); // FUN_0043d2a0, inlined in retail
}

void CNNPause::DoAction(int action)
{
    // FUN_004a7210 (thiscall, RET 4).
    wchar_t text[0x400];
    switch (action)
    {
    case 0:
    case PAUSE_ACTION_RESUME:
        ResumeAndDelete();
        return;
    case PAUSE_ACTION_SAVE:
    case PAUSE_ACTION_LOAD:
    {
        // Save / load. The window is deleted before the load/save one opens.
        SetClientServerTickPause(true);
        ResumeAndDelete();
        OpenNNLoadSave(action == PAUSE_ACTION_SAVE ? NN_LOAD_SAVE_MODE_SAVE : NN_LOAD_SAVE_MODE_LOAD);
        SetClientServerTickPause(false);
        return;
    }
    case PAUSE_ACTION_OPTIONS:
    {
        SetClientServerTickPause(true);
        ResumeAndDelete();
        CWin3D* const preferences = WinFactoryCreate("NN_Preferences", "NN_Preferences", nullptr,
                                                    nullptr);
        if (preferences != nullptr)
            static_cast<CWinControl*>(preferences)->CaptureMouse();
        SetClientServerTickPause(false);
        return;
    }
    case PAUSE_ACTION_MAIN_MENU:
        // "Quit?"; the answer comes back through slot 23 (0x3006).
        GetIDsStringWWithRawFallback(IDS_QUIT_TO_MAIN_MENU, text, 0x400);
        NNConfirmOpen(this, text, nullptr);
        return;
    case PAUSE_ACTION_EXIT_GAME:
        MenuNavSetIntroModeRequest(2); // DAT_0067c200
        HUDPostCommand(USER_EXIT_GAME, 0);
        ResumeAndDelete();
        return;
    case 7:
        MenuNavSetIntroModeRequest(3);
        GetIDsStringWWithRawFallback(IDS_CONFIRM_LEAVE_SERVER, text, 0x400);
        NNConfirmOpen(this, text, nullptr);
        return;
    default:
        return;
    }
}

void CNNPause::CloseNow()
{
    // FUN_004a7560.
    ResumeAndDelete();
}

void NNPauseOpen()
{
    // FUN_004a75c0.
    if (g_NNScreenUp)
        return;
    if (IsClientServerTickPaused())
        return;
    if (IsClientLocationInTransition()) // DAT_00668761
        return;
    if (GetClientMouseCursorDrawFlag() != 0)
    {
        if (!IsPlayerDockedRetail() && GetPlayerObjRW() == nullptr)
            return;
    }
    if (Win3DFindByClassName("NN_Pause") != nullptr)
        return;
    CWin3D* const created = WinFactoryCreate("NN_Pause", "NN_Pause", nullptr, nullptr);
    if (created == nullptr)
        return;
    CNNPause* const pause = static_cast<CNNPause*>(created);
    Vector const zero = {0.0f, 0.0f, 0.0f};
    pause->SetProperty(WIN_PROP_PLACE_AT_OFFSET, reinterpret_cast<uintptr_t>(&zero), 0);
    pause->CaptureMouse();
}
