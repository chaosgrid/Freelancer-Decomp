// The NeuroNet system glue: NNSystemInit and NNSystemShutdown, the modal pause and resume, and the
// NN_MainButton and mission-message helpers. The arrival caption window is in nn_arrival_text.cpp.
// Declared in nn_modal.h.
//
// Retail: freelancer.exe, the NeuroNet system functions.

#include "NeuroNet/nn_modal.h"

#include "Core/player_state.h" // GetPlayerBaseIDRetail (DAT_00673358), GetPlayerStarSystemIDRetail
#include "NeuroNet/Economy/client_base_market.h" // GetClientCurrentLocationBaseData (FUN_0043b630)
#include "Core/globals.h"       // SetClientServerTickPause (FUN_0042d6f0), GetClientFrameTimeCapped
#include "Space/HUD/hud_comm.h"      // HUDCommIsWindowOpen (FUN_004cc8d0)
#include "Common/Fonts/ids_strings.h"   // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Common/mouse.h" // Get/SetClientMouseCursorDrawFlag (FUN_0041dd90 / FUN_0041dda0)
#include "GameFlow/location_controller.h" // GetClientCurrentBaseStridName (FUN_0043bbe0)
#include "NeuroNet/Economy/infocard_map.h"  // InfocardMapCreate / InfocardMapDestroy (FUN_00458790 / FUN_00458860)
#include "NeuroNet/Missions/knowledge_map.h" // KnowledgeMapCreate / KnowledgeMapDestroy (FUN_00459830 / FUN_00459900)
#include "Interface/cargo_bar_control.h"
#include "Common/Fonts/font_string.h"   // FontString::Construct (FUN_004144b0)
#include "NeuroNet/Controls/nn_rollover.h"   // NNRolloverShowHoverGlobal (FUN_004b62d0)
#include "Interface/tooltip_hover.h" // ToolTipHoverInfo, ToolTipHoverInfo::Reset (FUN_004963a0)
#include "GameFlow/nav_bar.h"       // NavBarHasServiceWindow (FUN_00442720)
#include "NeuroNet/nn_arrival_text.h"
#include "NeuroNet/Economy/nn_inventory.h"  // IsPlayerDockedRetail (FUN_004c4810)
#include "NeuroNet/nn_main_button.h"
#include "NeuroNet/nn_messaging.h"  // NNVoiceInit (FUN_00489de0)
#include "NeuroNet/Economy/nn_trade.h"      // g_NNTrade (DAT_006724b4)
#include "NeuroNet/Missions/nn_story_star.h" // g_MissionObjectiveWindow (DAT_00672400), StoryStarReset
#include "NeuroNet/Controls/nn_text_control.h"
#include "NeuroNet/Controls/nn_text_scratch.h" // g_NNTextScratchA/B, g_NNTextScratchCapacity
#include "NeuroNet/Controls/nn_ui_pulse.h"   // g_NNPalettePaleGreen (DAT_00679b90)
#include "Space/player_behavior.h" // OnMouseFlightRawMessage (FUN_004c80f0)
#include "GameFlow/room_control.h"  // CRoomRuntime, GetRoomRuntimeRoomID (runtime +0x38)
#include "Space/space_letterbox.h" // IsLetterboxVisible (FUN_0041a3e0)
#include "Interface/win3d.h"         // CWin3D::DeleteTree (FUN_0043d2a0)
#include "Interface/win_factory.h"   // WinFactoryCreate (FUN_0059db20)

#include "Common/Goods.h"  // BaseData::get_base_id
#include "Common/FLIDMaker.h"     // CreateID, MakeLocationID
#include "Common/Universe.h"
#include "Resources/StringIDs.h"

#include <stdio.h>
#include <wchar.h>
#include <windows.h>

bool g_NNScreenUp = false;              // DAT_0067dcc8
CNNMainButton* g_NNMainButton = nullptr; // DAT_0066d3f0

namespace
{
    // DAT_0066d344 -- set by the static initializer LAB_0045a0e0 to
    // CreateID("click_on_characters_and_buttons"); only reader FUN_0045a270 (0x0045a37e).
    unsigned const NN_VOICE_CLICK_ON_CHARACTERS_ID = CreateID("click_on_characters_and_buttons");
}

void NNMainButtonOnModalOpen()
{
    // FUN_0045a460.
    if (g_NNMainButton == nullptr)
        return;
    g_NNMainButton->ClosePanel();
}

void NNMainButtonSetPanelOrigin(int panelID, Vector const* origin)
{
    // FUN_0045a780.
    if (g_NNMainButton == nullptr)
        return;
    g_NNMainButton->SetPanelOrigin(panelID, origin);
}

CWinControl* NNMainButtonGetPanelButton(int panelID)
{
    // FUN_0045a7a0.
    if (g_NNMainButton == nullptr)
        return nullptr;
    return g_NNMainButton->GetPanelButton(panelID);
}

bool NNMainButtonHasActivePanel()
{
    // FUN_0045a470.
    if (g_NNMainButton == nullptr)
        return false;
    return g_NNMainButton->HasActivePanel();
}

CWinControl* g_NNMissionMessage = nullptr; // DAT_00671ff4

void NNMissionMessageDestroy()
{
    // FUN_0048a130. The pointer is not cleared here; the window's dtor (0x0048a46c) does that.
    CWinControl* const window = g_NNMissionMessage;
    if (window == nullptr)
        return;
    g_NNScreenUp = false;
    CWin3D::DeleteTree(window);
}

unsigned char g_NNStoryStarKeepPending = 0; // DAT_0066d35a

void NNSystemInit(bool createMainButton)
{
    // FUN_0045a100 (cdecl). Nothing when NN_MainButton already exists.
    if (g_NNMainButton != nullptr)
        return;
    g_NNStoryStarKeepPending = 0;
    KnowledgeMapCreate(); // DAT_0066d334, interface\KnowledgeMap.ini
    InfocardMapCreate();  // DAT_0066d320, interface\InfocardMap.ini
    if (createMainButton)
        WinFactoryCreate("NN_MainButton", "NN_MainButton", nullptr, nullptr);
    NNVoiceInit();
}

void NNSystemShutdown()
{
    // FUN_0045a140 (cdecl).
    // The pointer is re-read between Destroy and delete.
    if (g_NNMainButton != nullptr)
    {
        g_NNMainButton->Destroy();
        if (g_NNMainButton != nullptr)
            delete g_NNMainButton;
    }
    if (g_NNTrade != nullptr)
        g_NNTrade->SetProperty(WIN_MSG_HIDE, 0, 0);
    KnowledgeMapDestroy();
    InfocardMapDestroy();
    NNArrivalTextDestroy();
    // FUN_004b9bb0: the DAT_00672328 pending list unless DAT_0066d35a, then the DAT_00672400
    // banner.
    StoryStarReset();
    NNMissionMessageDestroy();
}

void NNMainButtonOnUnclaimedMouse(unsigned msg, unsigned wParam, unsigned lParam)
{
    // FUN_0045a270 (cdecl, 3 args).
    (void)wParam;
    (void)lParam;

    if (GetClientMouseCursorDrawFlag() == 0)
        return;
    if (g_NNScreenUp)
        return;

    // FUN_004c4810 inlined. In space the message goes to FUN_004c80f0 (0x0045a424).
    if ((GetPlayerBaseIDRetail() & 0x3fffffff) == 0)
    {
        OnMouseFlightRawMessage(msg);
        return;
    }

    if (g_NNMainButton == nullptr)
        return;
    if (NavBarHasServiceWindow())
        return;
    if (g_NNMainButton->HasActivePanel())
        return;

    ToolTipHoverInfo record;
    record.Reset();
    record.m_IDs = 0x45e;
    record.m_IDsAlt = 0x45e;
    // In the base's "Cityscape" room (runtime +0x38) the ids are 0x3a0 instead.
    CRoomRuntime* const runtime = GetClientCurrentLocationRuntime();
    BaseData* const base = GetClientCurrentLocationBaseData();
    if (runtime != nullptr && base != nullptr &&
        GetRoomRuntimeRoomID(runtime) == MakeLocationID(base->GetBaseID(), "Cityscape"))
    {
        record.m_IDs = 0x3a0;
        record.m_IDsAlt = 0x3a0;
    }

    // Eight seconds.
    NNRolloverShowHoverGlobal(&record, NNFloatBits(0x41000000));
    NNVoiceEnqueue(NN_VOICE_CLICK_ON_CHARACTERS_ID, 0);
}

unsigned char NNModalPauseGame()
{
    // FUN_004a7670.
    SetClientServerTickPause(true);
    unsigned char const previous = GetClientMouseCursorDrawFlag();
    SetClientMouseCursorDrawFlag(1);
    return previous;
}

void NNModalResumeGame(unsigned char cursorDrawFlag)
{
    // FUN_004a7690.
    SetClientServerTickPause(false);
    SetClientMouseCursorDrawFlag(cursorDrawFlag);
}
