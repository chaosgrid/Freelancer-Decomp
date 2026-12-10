// The NeuroNet system glue: NNSystemInit and NNSystemShutdown, the modal pause and resume, and the
// CNNMainButton and mission-message helpers. The arrival caption window is in NNArrivalText.cpp.
// Declared in NNModal.h.
//
// Retail: freelancer.exe, the NeuroNet system functions.

#include "NNModal.h"

#include "Core/Player.h"
#include "NeuroNet/Economy/BaseMarket.h"
#include "Core/FrameTimer.h"
#include "Space/HUD/HUDComm.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "GameFlow/LocationController.h"
#include "NeuroNet/Economy/InfocardMap.h"
#include "NeuroNet/Missions/KnowledgeMap.h"
#include "Interface/Controls/CargoBarControl.h"
#include "Common/Fonts/FontString.h"
#include "Interface/Controls/NNRolloverControl.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "GameFlow/NavBar.h"
#include "NNArrivalText.h"
#include "NNMainButton.h"
#include "NNMessaging.h"
#include "NeuroNet/Economy/NNTrade.h"
#include "NeuroNet/Missions/NNStoryStar.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "GameFlow/RoomControl.h"
#include "Space/Letterbox.h"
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
    // The voice line NNMainButtonOnUnclaimedMouse queues.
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

// Retail: 0x0048a130
void NNMissionMessageDestroy()
{
    // The pointer is not cleared here; the window's destructor does that.
    CWinControl* const window = g_NNMissionMessage;
    if (window == nullptr)
        return;
    g_NNScreenUp = false;
    CWin3D::DeleteTree(window);
}

unsigned char g_NNStoryStarKeepPending = 0;

// Retail: 0x0045a100
void NNSystemInit(bool createMainButton)
{
    // Nothing when CNNMainButton already exists.
    if (g_NNMainButton != nullptr)
        return;
    g_NNStoryStarKeepPending = 0;
    KnowledgeMapCreate(); // interface\KnowledgeMap.ini
    InfocardMapCreate();  // interface\InfocardMap.ini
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
    // The story star's pending list unless g_NNStoryStarKeepPending, then the mission-objective
    // banner.
    StoryStarReset();
    NNMissionMessageDestroy();
}

// Retail: 0x0045a270
void NNMainButtonOnUnclaimedMouse(unsigned msg, unsigned wParam, unsigned lParam)
{
    (void)wParam;
    (void)lParam;

    if (GetClientMouseCursorDrawFlag() == 0)
        return;
    if (g_NNScreenUp)
        return;

    // In space the message goes to the mouse-flight hook.
    if ((GetPlayerBaseID() & FLIDMaker::ID_VALUE_MASK) == 0)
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
    // In the base's "Cityscape" room the ids are 0x3a0 instead.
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
