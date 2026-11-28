// The NeuroNet system glue: NnSystemInit and NnSystemShutdown, the modal pause and resume, and the
// NN_MainButton and mission-message helpers. The arrival caption window is in nn_arrival_text.cpp.
// Declared in nn_modal.h.
//
// Retail: freelancer.exe, the NeuroNet system functions.

#include "NeuroNet/nn_modal.h"

#include "Core/player_state.h" // GetPlayerBaseIdRetail (DAT_00673358), GetPlayerStarSystemIdRetail
#include "NeuroNet/Economy/client_base_market.h" // GetClientCurrentLocationBaseData (FUN_0043b630)
#include "Core/globals.h"       // SetClientServerTickPause (FUN_0042d6f0), GetClientFrameTimeCapped
#include "Space/HUD/hud_comm.h"      // HudCommIsWindowOpen (FUN_004cc8d0)
#include "Common/Fonts/ids_strings.h"   // GetIdsStringWWithRawFallback (FUN_004347e0)
#include "Common/mouse.h" // Get/SetClientMouseCursorDrawFlag (FUN_0041dd90 / FUN_0041dda0)
#include "GameFlow/location_controller.h" // GetClientCurrentBaseStridName (FUN_0043bbe0)
#include "NeuroNet/Economy/infocard_map.h"  // InfocardMapCreate / InfocardMapDestroy (FUN_00458790 / FUN_00458860)
#include "NeuroNet/Missions/knowledge_map.h" // KnowledgeMapCreate / KnowledgeMapDestroy (FUN_00459830 / FUN_00459900)
#include "Interface/cargo_bar_control.h"
#include "Common/Fonts/font_string.h"   // FFontString::Construct (FUN_004144b0)
#include "NeuroNet/Controls/nn_rollover.h"   // NnRolloverShowHoverGlobal (FUN_004b62d0)
#include "Interface/tooltip_hover.h" // FToolTipHoverInfo, FToolTipHoverInfo::Reset (FUN_004963a0)
#include "GameFlow/nav_bar.h"       // NavBarHasServiceWindow (FUN_00442720)
#include "NeuroNet/nn_arrival_text.h"
#include "NeuroNet/Economy/nn_inventory.h"  // IsPlayerDockedRetail (FUN_004c4810)
#include "NeuroNet/nn_main_button.h"
#include "NeuroNet/nn_messaging.h"  // NnVoiceInit (FUN_00489de0)
#include "NeuroNet/Economy/nn_trade.h"      // G_NnTrade (DAT_006724b4)
#include "NeuroNet/Missions/nn_story_star.h" // G_MissionObjectiveWindow (DAT_00672400), StoryStarReset
#include "NeuroNet/Controls/nn_text_control.h"
#include "NeuroNet/Controls/nn_text_scratch.h" // G_NnTextScratchA/B, G_NnTextScratchCapacity
#include "NeuroNet/Controls/nn_ui_pulse.h"   // G_NnPalettePaleGreen (DAT_00679b90)
#include "Space/player_behavior.h" // OnMouseFlightRawMessage (FUN_004c80f0)
#include "GameFlow/room_control.h"  // FRoomRuntime, GetRoomRuntimeRoomId (runtime +0x38)
#include "Space/space_letterbox.h" // IsLetterboxVisible (FUN_0041a3e0)
#include "Interface/win3d.h"         // Win3DDeleteTree (FUN_0043d2a0)
#include "Interface/win_factory.h"   // WinFactoryCreate (FUN_0059db20)

#include "common_goods.h"  // BaseData::get_base_id
#include "common_id.h"     // CreateID, MakeLocationID
#include "common_universe.h"
#include "string_ids.h"

#include <stdio.h>
#include <wchar.h>
#include <windows.h>

bool G_bNnScreenUp = false;              // DAT_0067dcc8
NN_MainButton* G_NnMainButton = nullptr; // DAT_0066d3f0

namespace
{
    // DAT_0066d344 -- set by the static initializer LAB_0045a0e0 to
    // CreateID("click_on_characters_and_buttons"); only reader FUN_0045a270 (0x0045a37e).
    unsigned const G_NnVoiceClickOnCharactersId = CreateID("click_on_characters_and_buttons");
}

void NnMainButtonOnModalOpen()
{
    // FUN_0045a460.
    if (G_NnMainButton == nullptr)
        return;
    G_NnMainButton->ClosePanel();
}

void NnMainButtonSetPanelOrigin(int PanelId, Vector const* Origin)
{
    // FUN_0045a780.
    if (G_NnMainButton == nullptr)
        return;
    G_NnMainButton->SetPanelOrigin(PanelId, Origin);
}

WinControl* NnMainButtonGetPanelButton(int PanelId)
{
    // FUN_0045a7a0.
    if (G_NnMainButton == nullptr)
        return nullptr;
    return G_NnMainButton->GetPanelButton(PanelId);
}

bool NnMainButtonHasActivePanel()
{
    // FUN_0045a470.
    if (G_NnMainButton == nullptr)
        return false;
    return G_NnMainButton->HasActivePanel();
}

WinControl* G_NnMissionMessage = nullptr; // DAT_00671ff4

void NnMissionMessageDestroy()
{
    // FUN_0048a130. The pointer is not cleared here; the window's dtor (0x0048a46c) does that.
    WinControl* const Window = G_NnMissionMessage;
    if (Window == nullptr)
        return;
    G_bNnScreenUp = false;
    Win3DDeleteTree(Window);
}

unsigned char G_bNnStoryStarKeepPending = 0; // DAT_0066d35a

void NnSystemInit(bool bCreateMainButton)
{
    // FUN_0045a100 (cdecl). Nothing when NN_MainButton already exists.
    if (G_NnMainButton != nullptr)
        return;
    G_bNnStoryStarKeepPending = 0;
    KnowledgeMapCreate(); // DAT_0066d334, interface\KnowledgeMap.ini
    InfocardMapCreate();  // DAT_0066d320, interface\InfocardMap.ini
    if (bCreateMainButton)
        WinFactoryCreate("NN_MainButton", "NN_MainButton", nullptr, nullptr);
    NnVoiceInit();
}

void NnSystemShutdown()
{
    // FUN_0045a140 (cdecl).
    // The pointer is re-read between Destroy and delete.
    if (G_NnMainButton != nullptr)
    {
        G_NnMainButton->Destroy();
        if (G_NnMainButton != nullptr)
            delete G_NnMainButton;
    }
    if (G_NnTrade != nullptr)
        G_NnTrade->SetProperty(kWinMsgHide, 0, 0);
    KnowledgeMapDestroy();
    InfocardMapDestroy();
    NnArrivalTextDestroy();
    // FUN_004b9bb0: the DAT_00672328 pending list unless DAT_0066d35a, then the DAT_00672400
    // banner.
    StoryStarReset();
    NnMissionMessageDestroy();
}

void NnMainButtonOnUnclaimedMouse(unsigned Msg, unsigned WParam, unsigned LParam)
{
    // FUN_0045a270 (cdecl, 3 args).
    (void)WParam;
    (void)LParam;

    if (GetClientMouseCursorDrawFlag() == 0)
        return;
    if (G_bNnScreenUp)
        return;

    // FUN_004c4810 inlined. In space the message goes to FUN_004c80f0 (0x0045a424).
    if ((GetPlayerBaseIdRetail() & 0x3fffffffu) == 0)
    {
        OnMouseFlightRawMessage(Msg);
        return;
    }

    if (G_NnMainButton == nullptr)
        return;
    if (NavBarHasServiceWindow())
        return;
    if (G_NnMainButton->HasActivePanel())
        return;

    FToolTipHoverInfo Record;
    Record.Reset();
    Record.Ids = 0x45e;
    Record.IdsAlt = 0x45e;
    // In the base's "Cityscape" room (runtime +0x38) the ids are 0x3a0 instead.
    FRoomRuntime* const Runtime = GetClientCurrentLocationRuntime();
    BaseData* const Base = GetClientCurrentLocationBaseData();
    if (Runtime != nullptr && Base != nullptr &&
        GetRoomRuntimeRoomId(Runtime) == MakeLocationID(Base->get_base_id(), "Cityscape"))
    {
        Record.Ids = 0x3a0;
        Record.IdsAlt = 0x3a0;
    }

    // Eight seconds.
    NnRolloverShowHoverGlobal(&Record, NnFloatBits(0x41000000));
    NnVoiceEnqueue(G_NnVoiceClickOnCharactersId, 0);
}

unsigned char NnModalPauseGame()
{
    // FUN_004a7670.
    SetClientServerTickPause(true);
    unsigned char const bPrevious = GetClientMouseCursorDrawFlag();
    SetClientMouseCursorDrawFlag(1);
    return bPrevious;
}

void NnModalResumeGame(unsigned char bCursorDrawFlag)
{
    // FUN_004a7690.
    SetClientServerTickPause(false);
    SetClientMouseCursorDrawFlag(bCursorDrawFlag);
}
