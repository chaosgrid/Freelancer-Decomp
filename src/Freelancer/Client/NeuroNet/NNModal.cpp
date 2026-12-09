// The NeuroNet system glue: NNSystemInit and NNSystemShutdown, the modal pause and resume, and the
// NN_MainButton and mission-message helpers. The arrival caption window is in NNArrivalText.cpp.
// Declared in NNModal.h.
//
// Retail: freelancer.exe, the NeuroNet system functions.

#include "NNModal.h"

#include "Core/Player.h" // GetPlayerBaseID (DAT_00673358), GetPlayerStarSystemID
#include "NeuroNet/Economy/BaseMarket.h"
#include "Core/FrameTimer.h"    // SetClientServerTickPause (FUN_0042d6f0), GetClientFrameTimeCapped
#include "Space/HUD/HUDComm.h"      // HUDCommIsWindowOpen (FUN_004cc8d0)
#include "Common/Fonts/IDsStrings.h"   // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Common/Mouse.h" // Get/SetClientMouseCursorDrawFlag (FUN_0041dd90 / FUN_0041dda0)
#include "GameFlow/LocationController.h" // GetClientCurrentBaseStridName (FUN_0043bbe0)
#include "NeuroNet/Economy/InfocardMap.h"
#include "NeuroNet/Missions/KnowledgeMap.h"
#include "Interface/Controls/CargoBarControl.h"
#include "Common/Fonts/FontString.h"   // FontString::Construct (FUN_004144b0)
#include "Interface/Controls/NNRolloverControl.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "GameFlow/NavBar.h"
#include "NNArrivalText.h"
#include "NNMainButton.h"
#include "NNMessaging.h"
#include "NeuroNet/Economy/NNTrade.h"
#include "NeuroNet/Missions/NNStoryStar.h" // g_MissionObjectiveWindow (DAT_00672400), StoryStarReset
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/TextScratch.h" // g_NNTextScratchA/B, g_NNTextScratchCapacity
#include "Interface/Controls/UIPulse.h"   // g_NNPalettePaleGreen (DAT_00679b90)
#include "Space/PlayerBehavior.h"
#include "GameFlow/RoomControl.h"  // CRoomRuntime::GetRoomID (runtime +0x38)
#include "Space/Letterbox.h" // IsLetterboxVisible (FUN_0041a3e0)
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"

#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include "Resources/StringIDs.h"

#include <stdio.h>
#include <wchar.h>
#include <windows.h>

bool g_NNScreenUp = false;
CNNMainButton* g_NNMainButton = nullptr;

// Constants local to this file.
namespace
{
    // DAT_0066d344 -- set by the static initializer LAB_0045a0e0 to
    // CreateID("click_on_characters_and_buttons"); only reader FUN_0045a270 (0x0045a37e).
    unsigned const NN_VOICE_CLICK_ON_CHARACTERS_ID = CreateID("click_on_characters_and_buttons");
} // namespace

// Retail: 0x0045a460
void NNMainButtonOnModalOpen()
{
    if (g_NNMainButton == nullptr)
        return;
    g_NNMainButton->ClosePanel();
}

// Retail: 0x0045a780
void NNMainButtonSetPanelOrigin(int panelID, Vector const* origin)
{
    if (g_NNMainButton == nullptr)
        return;
    g_NNMainButton->SetPanelOrigin(panelID, origin);
}

// Retail: 0x0045a7a0
CWinControl* NNMainButtonGetPanelButton(int panelID)
{
    if (g_NNMainButton == nullptr)
        return nullptr;
    return g_NNMainButton->GetPanelButton(panelID);
}

// Retail: 0x0045a470
bool NNMainButtonHasActivePanel()
{
    if (g_NNMainButton == nullptr)
        return false;
    return g_NNMainButton->HasActivePanel();
}

CWinControl* g_NNMissionMessage = nullptr;

void NNMissionMessageDestroy()
{
    // FUN_0048a130. The pointer is not cleared here; the window's dtor (0x0048a46c) does that.
    CWinControl* const window = g_NNMissionMessage;
    if (window == nullptr)
        return;
    g_NNScreenUp = false;
    CWin3D::DeleteTree(window);
}

unsigned char g_NNStoryStarKeepPending = 0;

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

// Retail: 0x0045a140
void NNSystemShutdown()
{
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
    if ((GetPlayerBaseID() & 0x3fffffff) == 0)
    {
        OnMouseFlightRawMessage(msg);
        return;
    }

    if (g_NNMainButton == nullptr)
        return;
    if (CNavBar::HasServiceWindow())
        return;
    if (g_NNMainButton->HasActivePanel())
        return;

    ToolTipHoverInfo record;
    record.Reset();
    record.IDs = 0x45e;
    record.IDsAlt = 0x45e;
    // In the base's "Cityscape" room (runtime +0x38) the ids are 0x3a0 instead.
    CRoomRuntime* const runtime = GetClientCurrentLocationRuntime();
    BaseData* const base = GetClientCurrentLocationBaseData();
    if (runtime != nullptr && base != nullptr &&
        runtime->GetRoomID() == MakeLocationID(base->GetBaseID(), "Cityscape"))
    {
        record.IDs = 0x3a0;
        record.IDsAlt = 0x3a0;
    }

    // Eight seconds.
    NNRolloverShowHoverGlobal(&record, 8.0f);
    NNVoiceEnqueue(NN_VOICE_CLICK_ON_CHARACTERS_ID, 0);
}

// Retail: 0x004a7670
unsigned char NNModalPauseGame()
{
    SetClientServerTickPause(true);
    unsigned char const previous = GetClientMouseCursorDrawFlag();
    SetClientMouseCursorDrawFlag(1);
    return previous;
}

// Retail: 0x004a7690
void NNModalResumeGame(unsigned char cursorDrawFlag)
{
    SetClientServerTickPause(false);
    SetClientMouseCursorDrawFlag(cursorDrawFlag);
}
